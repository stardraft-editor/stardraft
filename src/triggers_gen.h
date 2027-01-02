#pragma once
// The code of the triggers (epScript) and the problems found on the way: one run over a set (src/triggers_gen.cpp, the
// only file that includes this).
#include "file_write.h"
#include "json.h"
#include "stardraft/ai_blocks.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/drawing.h"
#include "stardraft/game_time.h"
#include "stardraft/media.h"
#include "stardraft/msqc.h"
#include "stardraft/trigger_cards.h"
#include "stardraft/trigger_menus.h"
#include "stardraft/trigger_text_fx.h"
#include "stardraft/trigger_timers.h"
#include "triggers_parts.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <unordered_map>

#include "data/eud_names.inc"

namespace stardraft {
using namespace triggerparts;

namespace {

std::string indentLines(const std::string& code, const std::string& pad) {
    std::string out;
    std::istringstream in(code);
    for (std::string line; std::getline(in, line);) out += pad + line + "\n";
    return out;
}

std::string pickedLookup(const TriggerMapInfo::PlacedUnit& u) {
    return "        if (cu.unitType == " + std::to_string(u.type) + " && cu.owner == " + std::to_string(u.owner) + " && cu.posX == " + std::to_string(u.x) +
           " && cu.posY == " + std::to_string(u.y) + ") {\n            pu_" + std::to_string(u.serial) + " = cu;\n            pu_" + std::to_string(u.serial) +
           "_gen = cu.uniquenessIdentifier;\n        }\n";
}


struct Gen {
    const TriggerMapInfo& map;
    std::vector<TriggerIssue>& issues;
    std::map<std::string, const TriggerNode*> vars;
    const TriggerNode* trigger = nullptr;
    std::string globals;  // timers, declared at the top
    std::set<std::string> helpers;  // helper functions the code uses (sd_upgradeAddr, ...)
    std::set<std::string> buttonSets;  // the sets of Replace a button ("": a variable's)
    int endLoops = 0;               // blocks for other players ("who"): their loop variables' numbers
    int nearestCameras = 0;         // Center the camera on the nearest unit: their variables' numbers
    std::string asPlayerFns;        // conditions checked as another player: a function each (sd_asN), before the trigger that has them
    std::string paramList, paramNames;  // an own block's parameters and the local variables, for those functions: ", v_unit: CUnit, v_unit_gen" and by name
    std::list<TriggerNode> locals;      // the local variables of the code so far (`vars` has the ones that a block can use)

    // A block's "who" (the player it acts for): the players' mask (bits 0-7); 0 for the current player. An action takes
    // a player, all players or a force; a value that is none of these is an error.
    // A "who" that is a variable, a number or a value from the game: its expression (one player, 0 to 11); "" when it is
    // the current player, a player by name or a group (whoMask).
    std::string whoExpr(const TriggerCall& c, const TriggerDef& d) {
        const int i = d.param("who");
        if (i < 0) return "";
        const bool block = i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty();
        const std::string who = raw(c, d, "who");
        static const std::set<std::string> named = {"", "CurrentPlayer", "AllPlayers", "Foes", "Allies", "NeutralPlayers", "NonAlliedVictoryPlayers"};
        const bool byName = named.count(who) || (who.size() >= 2 && who[0] == 'P' && std::isdigit(static_cast<unsigned char>(who[1]))) ||
                            who.rfind("Force", 0) == 0;
        return block || !byName ? value(c, d, i) : "";
    }

    unsigned whoMask(const TriggerCall& c, const TriggerDef& d) {
        if (!whoExpr(c, d).empty()) return 0;
        const std::string who = raw(c, d, "who");
        if (who.empty() || who == "CurrentPlayer") return 0;
        unsigned mask = 0;
        if (who == "AllPlayers") mask = 0xFF;
        else if (who.size() >= 2 && who[0] == 'P' && std::isdigit(static_cast<unsigned char>(who[1]))) {
            const int pn = std::atoi(who.c_str() + 1);
            if (pn >= 1 && pn <= 8) mask = 1u << (pn - 1);
        } else if (who.rfind("Force", 0) == 0) {
            const int f = std::atoi(who.c_str() + 5) - 1;
            for (int pl = 0; pl < 8; ++pl)
                if (map.playerForce[pl] == f) mask |= 1u << pl;
        }
        if (!mask) issue(TriggerIssue::Level::Error, &c, d.param("who"), d.title + " accepts the current player, Player 1 to Player 8, all players, or a force");
        return mask;
    }
    // Triggers in Definitions, by name, and every trigger's function. Run a trigger records what runs what.
    std::map<std::string, const TriggerNode*> definitions;
    std::map<const TriggerNode*, std::string> fnOf;
    std::map<const TriggerNode*, std::set<const TriggerNode*>> runs;
    // The address of a player's upgrade level, technology, a location's corners (BWAPI's tables; two blocks each for
    // the original and Brood War entries).
    std::string upgradeAddr(const std::string& pl, const std::string& u) { return helpers.insert("upgrade"), "sd_upgradeAddr(" + pl + ", " + tableIndex(u, 61) + ")"; }
    std::string techAddr(const std::string& pl, const std::string& t) { return helpers.insert("tech"), "sd_techAddr(" + pl + ", " + tableIndex(t, 44) + ")"; }
    std::string locAddr(const std::string& loc) { return helpers.insert("loc"), "sd_locAddr(" + loc + ")"; }
    int timers = 0;
    int counters = 0;     // Repeat depth
    std::map<const TriggerNode*, int> timerCounters;  // the timers whose frames or seconds passed are used: each one's first counter
    int timerValues = 0;                              // values that a timer block keeps in a constant (tl<n>, tc<n>): their numbers
    int unitLoops = 0;    // For each unit depth
    bool effects = false; // the map has effects: the unit loops pass over the units that make and move them
    int playerLoops = 0;  // For each player depth
    int playerBase = 0;   // the depth outside the loops: 1 in a text menu's line (the current player is the one who sees it)
    // Own blocks. In one, "the current player" is the player of the block that uses it: the use asks for For each player.
    bool inDefinition = false;
    std::set<const TriggerNode*> cpDefs;
    // True: "the current player" has no value here (a warning).
    bool noCurrentPlayer() {
        if (playerLoops) return false;
        if (inDefinition) return cpDefs.insert(trigger), false;
        return true;
    }
    // Copies of the own blocks with a parameter that is known when the map is built (TriggerSet::paramFixed: a text, which
    // property): the code has a function for each text and property that the block is used with. A copy is the trigger with
    // the values in the parameters' places. What the checks and the code's marks name is the trigger itself (originNode,
    // originCall).
    struct Copy {
        TriggerNode node;
        std::string with;  // the properties, for a message: "cooldown (frames)"
    };
    std::map<const TriggerNode*, std::map<std::vector<std::string>, std::unique_ptr<Copy>>> copies;
    std::map<const TriggerNode*, const TriggerNode*> originNodes;
    std::map<const TriggerCall*, const TriggerCall*> originCalls;
    std::set<const TriggerCall*> copiedProperty;  // blocks of copies whose property was a parameter: their value is a number
    const TriggerNode* originNode(const TriggerNode* n) const {
        const auto it = originNodes.find(n);
        return it == originNodes.end() ? n : it->second;
    }
    static bool hasFixed(const TriggerNode& n) {
        return std::any_of(n.params.begin(), n.params.end(), [](const TriggerNode& p) { return TriggerSet::paramFixed(TriggerSet::paramType(p)); });
    }
    // The values of the block's fixed parameters in a use.
    static std::vector<std::string> fixedValues(const TriggerNode& n, const std::vector<std::string>& args) {
        std::vector<std::string> out;
        for (size_t i = 0; i < n.params.size(); ++i)
            if (TriggerSet::paramFixed(TriggerSet::paramType(n.params[i]))) out.push_back(i < args.size() ? args[i] : n.params[i].variable.initial);
        return out;
    }
    const TriggerNode* findCopy(const TriggerNode& n, const std::vector<std::string>& values) const {
        const auto of = copies.find(&n);
        if (of == copies.end()) return nullptr;
        const auto it = of->second.find(values);
        return it == of->second.end() ? nullptr : &it->second->node;
    }
    const TriggerNode& makeCopy(const TriggerNode& n, const std::vector<std::string>& values) {
        std::unique_ptr<Copy>& copy = copies[&n][values];
        copy = std::make_unique<Copy>();
        copy->node = n;
        originNodes[&copy->node] = &n;
        std::vector<const TriggerCall*> from;
        eachCall(const_cast<TriggerNode&>(n), [&](TriggerCall& c) { from.push_back(&c); });  // (only looked at)
        size_t at = 0;
        eachCall(copy->node, [&](TriggerCall& c) { originCalls[&c] = from[at++]; });
        size_t k = 0;
        for (const TriggerNode& p : n.params) {
            const std::string type = TriggerSet::paramType(p);
            if (!TriggerSet::paramFixed(type)) continue;
            const std::string& v = values[k++];
            const bool text = type == "Text";
            if (!text)
                if (const TriggerProperty* prop = triggerProperty(type.substr(9), v)) copy->with += (copy->with.empty() ? "" : ", ") + prop->label;
            eachCall(copy->node, [&](TriggerCall& c) {
                const TriggerDef* d = TriggerDef::find(c.def);
                for (size_t i = 0; d && i < d->params.size() && i < c.args.size(); ++i) {
                    std::string& a = c.args[i];
                    const std::string& slot = d->params[i].type;
                    if (text && slot == "Text") replaceAll(a, "{" + p.name + "}", v);
                    else if (text && slot == "TextValues") {
                        std::vector<TriggerTextPart> parts = triggerTextParts(a);
                        bool found = false;
                        for (TriggerTextPart& part : parts)
                            if (part.kind == TriggerTextPart::Kind::Expression && part.text == p.name) {
                                part = {TriggerTextPart::Kind::Words, v, -1};
                                found = true;
                            }
                        if (found) a = triggerTextJoin(parts);
                    } else if (!text && slot == type && a == TriggerDef::kOwnParam + p.name) {
                        a = v;
                        if (!d->own) copiedProperty.insert(&c);
                    }
                }
            });
        }
        return copy->node;
    }

    // Whether an own block has a block like this in it, also through the own blocks that it uses.
    bool ownHas(const TriggerCall& use, const std::function<bool(const TriggerCall&, const TriggerDef&)>& like) const {
        std::set<const TriggerNode*> seen;
        const std::function<bool(const TriggerCall&)> in = [&](const TriggerCall& c) {
            const auto it = ownId(c.def) ? definitions.find(c.def.substr(std::strlen(TriggerDef::kOwnPrefix))) : definitions.end();
            if (it == definitions.end() || !seen.insert(it->second).second) return false;
            bool found = false;
            eachCall(const_cast<TriggerNode&>(*it->second), [&](TriggerCall& x) {  // (only looked at)
                const TriggerDef* d = TriggerDef::find(x.def);
                found = found || (d && x.enabled && (like(x, *d) || in(x)));
            });
            return found;
        };
        return in(use);
    }
    // A use of an own block: "act_Reward(0, 50)"; "" when it cannot be used (an error).
    std::string ownCall(const TriggerCall& c, const TriggerDef& d) {
        const auto it = definitions.find(d.title);
        if (it == definitions.end() || !fnOf.count(it->second)) {
            issue(TriggerIssue::Level::Error, &c, -1, d.title + " is off. Turn it on in Definitions");
            return "";
        }
        if (trigger) runs[originNode(trigger)].insert(it->second);
        const TriggerNode* node = it->second;
        if (hasFixed(*node)) {
            for (size_t i = 0; i < d.params.size(); ++i)
                if (d.params[i].type.rfind("Property:", 0) == 0) value(c, d, int(i));  // (its check)
            node = findCopy(*node, fixedValues(*node, c.args));
            if (!node) return "";  // (a block that uses itself: an error of its own)
        }
        if (cpDefs.count(node) && noCurrentPlayer()) issue(TriggerIssue::Level::Warning, &c, -1, d.title + " acts for the current player. Put it in For each player");
        std::string out = fnOf[node] + "(";
        for (size_t i = 0; i < d.params.size(); ++i) {
            if (TriggerSet::paramFixed(d.params[i].type)) continue;  // (in the function itself)
            const std::string v = raw(c, d, d.params[i].name.c_str());
            out += (out.back() != '(' ? ", " : "") + (d.params[i].type == "Player" ? playerNumber(c, int(i), v) : value(c, d, int(i)));
            if (d.params[i].type == "UnitRef") out += ", " + unitGenNow(c, int(i), v);
        }
        return out + ")";
    }
    static std::string unknownBlock(const char* kind, const TriggerCall& c) {
        if (ownId(c.def)) return std::string("There is no ") + kind + " in Definitions with the name " + c.def.substr(std::strlen(TriggerDef::kOwnPrefix));
        return std::string("Unknown ") + kind + " " + c.def;
    }
    int loops = 0;        // any loop's depth (Leave the loop)
    int sequenceDepth = 0;  // inside a Sequence (its Pauses belong to it)
    bool atMapStart = false;  // the trigger runs one time: in On map start or with Run once (a timer there never goes on)
    bool inMapStart = false;  // the trigger is in On map start
    int whileDepth = 0;       // inside a While loop, or its conditions
    bool turbo = true;        // the project has EUD Turbo (TriggerBuildOptions)
    bool unlimiter = false;   // the project has More units and sprites
    bool boardOfOne = false, boardOfUnits = false, boardsTold = false;  // the leaderboards for one player, and those of units owned
    std::set<std::string> unitPaints;  // the colors of Custom unit color (the game has room for 3)
    int localDepth = 0;   // inside Run local block, or an action only this computer sees (text, sound)
    std::set<uint32_t> pickedUnits;
    // The chat blocks: how a line is compared (0 the whole line, 1 its start, 2 its end, 3 anywhere, 4 any line) with a
    // text, and the texts that a number is read after (and which number). Each one's number: msqc_Chat<n>, msqc_ChatNum<n>.
    std::map<std::pair<int, std::string>, int> chatTests;
    std::map<std::pair<std::string, std::string>, int> chatNumbers;
    int fxRoom = 0;                            // the bytes of the longest text with an effect
    bool textFx = false;                       // a text with an effect (trigger_text_fx.h): a text on a line stops it
    bool cardBlocks = false;                   // a block of the command cards (trigger_cards.h)
    bool menuBlocks = false;                   // a block of the text menus (trigger_menus.h)
    bool music = false;                        // Play music: the music's player in afterTriggerExec
    bool musicTracks = false;                  // Play music track and the others: generated/sdmusic.eps (media.h)
    bool dotImages = false;                    // Draw dot image: generated/sddots.eps
    bool pictures = false;                     // Show picture and Hide picture: generated/sdpictures.eps (effect_picture.h)
    bool survives = false;                     // Survive deadly hit: its units are at the front of the list of units
    DrawPlan drawings;                         // the icons and texts that the blocks draw (drawing.h): generated/sddraw.eps
    const DrawArt* art = nullptr;
    int musics = 0;
    int shares = 0;                    // shared values (MSQC sends them): msqc_share<n>_...
    std::string perCycle;              // code for afterTriggerExec, every cycle
    bool debug = false;                // a debug build: indexes worked out in the game are checked
    std::vector<std::string> sites;    // debug build: where each checked index is ("trigger / block")
    std::vector<EudErrorSuspect>* suspects = nullptr;  // (TriggerSet::eudErrorSuspects)
    uint32_t refused = 0;
    const TriggerCall* curCall = nullptr;  // the block whose code is being made
    void suspect(EudErrorSuspect::Why why) {
        if (suspects && trigger && curCall) suspects->push_back({why, trigger, curCall});
    }
    std::string curTitle;              // the title of the block whose code is being made
    std::vector<TriggerCodeLine> marks;  // the blocks and nodes the code's marks name
    std::vector<bool> unitLoopOnePlayer;  // For each unit loops around the code: true for one player's units
    std::set<int> realUnitTypes;        // unit types the map has or the triggers make (deaths count for them)

    // Marks in the code, taken out at the end (generate): \x01<n>\x02 ... \x03 around a block's code, \x04<n>\x02 before
    // a trigger's or variable's lines. They give each line of the code its block.
    std::string mark(const TriggerCall& c, const std::string& code) {
        if (code.empty()) return code;
        const std::string open = "\x01" + std::to_string(marks.size()) + "\x02";
        marks.push_back({trigger, &c});
        if (code.back() == '\n') return open + code.substr(0, code.size() - 1) + "\x03\n";
        return open + code + "\x03";
    }
    std::string nodeMark(const TriggerNode& n) {
        marks.push_back({&n, nullptr});
        return "\x04" + std::to_string(marks.size() - 1) + "\x02";
    }

    // Debug build: an index worked out in the game, checked against the list's size.
    std::string checkIndex(const std::string& code, int size, EudErrorSuspect::Why why = EudErrorSuspect::Why::ListIndex) {
        if (!debug || code == "getcurpl()") return code;
        return "sd_idx(" + code + ", " + std::to_string(size) + ", " + debugSite(why) + ")";
    }
    std::string debugSite(EudErrorSuspect::Why why) {  // the number of this block's place in the messages
        suspect(why);
        helpers.insert("index");
        sites.push_back((trigger ? trigger->name : std::string("?")) + " / " + curTitle);
        return std::to_string(sites.size() - 1);
    }
    // Whether the code is a value that only the game knows, not a number, a name of the game's data or a player group.
    static bool workedOut(const std::string& code) {
        if (code.empty() || code == "getcurpl()" || code == "CurrentPlayer" || playerGroupName(code)) return false;
        if (code[0] == '$' || code[0] == '"' || code.rfind("EncodeUnit(", 0) == 0) return false;
        if (code.size() > 1 && code[0] == 'P' && isNumber(code.substr(1))) return false;
        char* end = nullptr;
        std::strtoull(code.c_str(), &end, 0);
        return *end != 0;
    }
    // Debug build: an entry of one of the game's tables (a player, a unit type) that the game works out. Past the table's
    // end is other memory, and StarCraft: Remastered stops the map at an address that it does not permit ("EUD ERROR").
    std::string tableIndex(const std::string& code, int size) { return debug && workedOut(code) ? checkIndex(code, size, EudErrorSuspect::Why::TableEntry) : code; }
    // Debug build: an address (or an EPD) that the game works out.
    std::string checkAddress(const std::string& code, bool epd) {
        if (!debug) return code;
        if (!workedOut(code)) {
            const unsigned long long typed = std::strtoull(code.c_str(), nullptr, 0);
            if (((epd ? 0x58A364u + 4 * uint32_t(typed) : uint32_t(typed)) & ~3u) == (refused & ~3u)) suspect(EudErrorSuspect::Why::SameAddress);
            return code;
        }
        helpers.insert("address");
        return std::string(epd ? "sd_adrEpd(" : "sd_adr(") + code + ", " + debugSite(EudErrorSuspect::Why::Address) + ")";
    }
    // Debug build: a value that a block's own code (the table in data/trigger_blocks.inc) puts in a table or an address.
    std::string checkedValue(const TriggerCall& c, const TriggerDef& d, int i) {
        const std::string code = value(c, d, i);
        if (!debug) return code;
        const TriggerParam& p = d.params[size_t(i)];
        if (p.type == "Address") return checkAddress(code, false);
        if (p.name == "epd") return checkAddress(code, true);
        if (i < int(c.args.size()) && vars.count(c.args[size_t(i)]) && vars.at(c.args[size_t(i)])->variable.kind == TriggerVariable::Kind::Constant) return code;
        if (p.type == "UnitType" || p.type == "UnitFilter") return tableIndex(code, 233);  // (with the groups, and 228: no unit type)
        if (triggerPlayerType(p.type)) return tableIndex(code, 27);                          // (with the groups)
        return code;
    }
    std::function<std::string(const std::string&, int)> indexCheck = [this](const std::string& code, int size) { return checkIndex(code, size); };
    TriggerExprResult gx(const std::string& text) { return triggerExpressionChecked(text, vars, counters, debug ? &indexCheck : nullptr); }

    void issue(TriggerIssue::Level l, const TriggerCall* c, int param, const std::string& m) { issues.push_back({l, trigger, c, param, m}); }

    int locationIndex(const std::string& name) const {
        for (size_t i = 0; i < map.locations.size(); ++i)
            if (!name.empty() && map.locations[i] == name) return int(i);
        return -1;
    }
    static bool isNumber(const std::string& v) {
        return !v.empty() && std::all_of(v.begin(), v.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); });
    }
    int unitId(const std::string& name) const {
        for (size_t i = 0; i < map.unitNames.size(); ++i)
            if (map.unitNames[i] == name) return int(i);
        return -1;
    }

    // The text of a chat block, in small letters (the line is too: sd_chatLine).
    std::string chatText(const TriggerCall& c, const TriggerDef& d) {
        std::string text = raw(c, d, "text");
        if (text.size() >= 2 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
        if (text.empty()) issue(TriggerIssue::Level::Error, &c, d.param("text"), "Type the chat text");
        else if (text.size() > 78) issue(TriggerIssue::Level::Error, &c, d.param("text"), "A chat text has at most 78 letters");
        for (char& ch : text)
            if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
        return text;
    }

    // A player as a number: P1 -> 0, the current player -> getcurpl().
    // The player of a block whose game table has Player 1 to Player 8 only (the selections, the start locations).
    std::string player8(const TriggerCall& c, const TriggerDef& d) { return tableIndex(player8Value(c, d), 8); }
    std::string player8Value(const TriggerCall& c, const TriggerDef& d) {
        const std::string p = playerValue(c, d.param("player"), raw(c, d, "player"));
        // A constant can be a number, a constant variable or a hex number: its value counts, not its text.
        const int i = d.param("player");
        const std::string v = raw(c, d, "player");
        bool past = isNumber(p) && std::atoi(p.c_str()) > 7;
        if (!past && !(i >= 0 && i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) && !v.empty() && v != "getcurpl()" && v != "CurrentPlayer" && !playerGroupName(v))
            if (const TriggerExprResult r = gx(v); r.ok && r.constant) past = r.value > 7;
        if (past) issue(TriggerIssue::Level::Error, &c, i, d.title + " accepts Player 1 to Player 8");
        return p;
    }
    // A player as an entry of a table; playerValue: to compare.
    std::string playerNumber(const TriggerCall& c, int i, const std::string& v) { return tableIndex(playerValue(c, i, v), 12); }
    std::string playerValue(const TriggerCall& c, int i, const std::string& v) {
        if (v == "getcurpl()" || v == "CurrentPlayer") {
            if (noCurrentPlayer()) issue(TriggerIssue::Level::Warning, &c, i, "\"the current player\" has a value only in For each player");
            return "getcurpl()";
        }
        if (v.size() >= 2 && v[0] == 'P' && std::isdigit(static_cast<unsigned char>(v[1]))) return std::to_string(std::atoi(v.c_str() + 1) - 1);
        // A value from the game, a variable or an expression (Player 1 is 0), as value() reads a player.
        if (i >= 0 && i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) return "(" + valueBlock(c.argBlocks[size_t(i)][0]) + ")";
        if (!v.empty() && !playerGroupName(v))
            if (const TriggerExprResult r = gx(v); r.ok) {
                if (r.constant && (r.value < 0 || r.value > 11)) issue(TriggerIssue::Level::Error, &c, i, "Use a player number from 0 to 11 (Player 1 is 0)");
                return r.constant ? r.code : "(" + r.code + ")";
            }
        issue(TriggerIssue::Level::Error, &c, i, "Select a player");
        return "0";
    }
    // A group of players (not one player): a variable cannot have one of these names.
    static bool playerGroupName(const std::string& v) {
        return v == "AllPlayers" || v == "Foes" || v == "Allies" || v == "NeutralPlayers" || v == "NonAlliedVictoryPlayers" || (v.size() == 6 && v.rfind("Force", 0) == 0 && v[5] >= '1' && v[5] <= '4');
    }
    // The players of a force of the map as bits (Force1: the first force); 0 for no force.
    unsigned forceMask(const std::string& group) const {
        unsigned mask = 0;
        if (playerGroupName(group) && group.rfind("Force", 0) == 0)
            for (int pl = 0, f = std::atoi(group.c_str() + 5) - 1; pl < 8; ++pl)
                if (map.playerForce[pl] == f) mask |= 1u << pl;
        return mask;
    }
    // A unit loop's test of the owner of the unit `cu`: a player from 9, the current player, a force, a variable or a value.
    std::string ownerFilter(const TriggerCall& c, const TriggerDef& d, const std::string& cu, const char* error) {
        const std::string owner = raw(c, d, "player");
        const int pi = d.param("player");
        const bool block = pi >= 0 && pi < int(c.argBlocks.size()) && !c.argBlocks[size_t(pi)].empty();
        if (!block && playerGroupName(owner)) {
            if (const unsigned mask = forceMask(owner)) {
                char m[16];
                std::snprintf(m, sizeof m, "0x%02X", mask);
                return "((" + std::string(m) + " >> " + cu + ".owner) & 1) != 0";
            }
            issue(TriggerIssue::Level::Error, &c, pi, error);
            return {};
        }
        return cu + ".owner == " + playerValue(c, pi, owner);
    }

    // A camera block's movement: the part of the way that is left which the camera goes in each frame (1 / n); 0: at once.
    int cameraPart(const TriggerCall& c, const TriggerDef& d) {
        const std::string how = raw(c, d, "how");
        return how == "smooth" ? 8 : how == "soft" ? 20 : 0;
    }

    // The place of a timer block's timer: "v_waveTimer", or a player's, "v_spellCooldown + 2"; "" when it has no timer (an error).
    std::string timerPlace(const TriggerCall& c, const TriggerDef& d) {
        const std::string name = raw(c, d, "timer");
        if (name.empty()) return issue(TriggerIssue::Level::Error, &c, d.param("timer"), "Select a timer"), "";
        const std::string code = target(c, d.param("timer"), "TimerTarget", name);
        const auto it = vars.find(name);
        if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::Timer) return "";
        if (!it->second->variable.timerEachPlayer) return code;
        value(c, d, d.param("player"));  // (one of its choices)
        return code + " + " + playerNumber(c, d.param("player"), raw(c, d, "player"));
    }
    // Without EUD Turbo the triggers run one time in 31 frames: a shorter timer cannot end at each of its ends.
    void shortTimer(int64_t ms, const TriggerCall* c, int param) {
        if (!turbo && ms < 31 * kGameFrameMs) issue(TriggerIssue::Level::Warning, c, param, "This timer can be shorter than a trigger cycle. Turn on EUD Turbo");
    }
    // A time in a timer block, as the two values that a timer function takes: exact frames and a rest. `add`: a time that is
    // added to the time left or taken from it, else one that starts now. A calculated one in seconds needs a line `before`.
    std::string timerTime(const TriggerCall& c, const TriggerDef& d, const char* name, bool add, std::string& before) {
        const int i = d.param(name);
        const bool length = d.params[size_t(i)].type == "TimerLength", frames = raw(c, d, "unit") == "f";
        value(c, d, d.param("unit"));  // (one of its choices)
        const std::string v = raw(c, d, name);
        int64_t ms = 0;
        std::string code;
        bool constant = false;
        if (i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) {
            code = value(c, d, i);
        } else if (!(constant = triggerTimerMs(v, frames, vars, ms))) {
            const TriggerExprResult r = gx(v);
            if (r.ok && r.constant) constant = true, ms = r.value < 0 || r.value > kTimerMaxMs ? r.value : r.value * (frames ? kGameFrameMs : 1000);
            else if (r.ok) code = r.code;
            else {
                const std::string need = length ? "The length must be a number above 0 or a constant" : "The time must be a number from 0 or a constant";
                issue(TriggerIssue::Level::Error, &c, i, v.empty() || v.find('.') != std::string::npos ? need : r.error);
                return "0, 0";
            }
        }
        if (constant) {
            const char* wrong = ms > kTimerMaxMs             ? length ? "The length is at most 1000000 seconds" : "The time is at most 1000000 seconds"
                                : length && ms <= 0          ? "The length must be a number above 0 or a constant"
                                : length && ms < kGameFrameMs ? "The length is at least one frame (0.042 seconds)"
                                : ms < 0                     ? "The time must be a number from 0 or a constant"
                                                             : nullptr;
            if (wrong) return issue(TriggerIssue::Level::Error, &c, i, wrong), "0, 0";
            if (length) shortTimer(ms, &c, i);
            const TimerSpan t = add ? timerSpan(ms) : timerSpanFromNow(ms);
            return std::to_string(t.frames) + ", " + std::to_string(t.rest);
        }
        if (frames) return code + (add ? ", 0" : ", 41");
        const std::string kept = "tl" + std::to_string(++timerValues);
        before = "const " + kept + " = " + (add ? "sd_timerAmount((" : "sd_timerLength((") + code + ") * 1000);\n";
        return kept + "[0], " + kept + "[1]";
    }

    // A value block: a number read from the game.
    std::string valueBlock(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d || !d->value) {
            issue(TriggerIssue::Level::Error, &c, -1, unknownBlock("value", c));
            return "0";
        }
        blockChecks(c, *d);
        if (d->own) {
            const std::string call = ownCall(c, *d);
            return call.empty() ? "0" : call;
        }
        const std::string& id = d->id;
        if (id == "val.timer") {
            const std::string what = raw(c, *d, "what"), place = timerPlace(c, *d);
            if (place.empty()) return "0";
            if (what == "frames" && !turbo) issue(TriggerIssue::Level::Warning, &c, d->param("what"), "Frames passed can skip numbers. Turn on EUD Turbo");
            if (what != "passed" && what != "frames") return "sd_timerLeft(" + place + ")";
            const TriggerNode* timer = vars.find(raw(c, *d, "timer"))->second;
            const size_t plus = place.find(" + ");  // (its place in the timer: a player's)
            const std::string frames = "tmPassed[" + std::to_string(timerCounters[timer]) + (plus == std::string::npos ? "" : place.substr(plus)) + "]";
            return what == "frames" ? frames : "(" + frames + " * 42 / 1000)";
        }
        if (id == "val.dirx" || id == "val.diry") {  // eudplib's lengthdir_256: 0 is up, as the game's directions
            helpers.insert("ldir");
            return std::string(id == "val.dirx" ? "sd_ldirX(" : "sd_ldirY(") + arg(c, *d, "d") + ", " + arg(c, *d, "a") + ")";
        }
        if (id == "val.chatnumber") {  // a number after the text in a player's chat line: each computer reads its own player's line, MSQC sends the number
            helpers.insert("chat");
            const std::string text = chatText(c, *d), which = raw(c, *d, "which");
            const int k = chatNumbers.insert({{text, which.empty() ? "1" : which}, int(chatNumbers.size()) + 1}).first->second;
            return "msqc_ChatNumNow" + std::to_string(k) + "[" + player8(c, *d) + "]";
        }
        if (id == "val.tileat" || id == "val.tileatxy" || id == "val.tileatunit") {  // the map's tiles, a copy made at Build (roadmap R58)
            helpers.insert("tile");
            const std::string group = raw(c, *d, "part") == "group" ? "1" : "0";
            if (id == "val.tileatunit") {
                const std::string u = unitRef(c, d->param("unit"), raw(c, *d, "unit"));
                return "sd_tileAt(" + u + ".posX, " + u + ".posY, " + group + ")";
            }
            if (id == "val.tileat") return "sd_tileAtLoc(" + arg(c, *d, "where") + ", " + group + ")";
            return "sd_tileAt(" + arg(c, *d, "x") + ", " + arg(c, *d, "y") + ", " + group + ")";
        }
        if (id == "val.groupsize") {
            const std::string g = raw(c, *d, "group");
            auto it = vars.find(g);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::UnitGroup) {
                issue(TriggerIssue::Level::Error, &c, d->param("group"), g.empty() ? "Select a unit group" : g + " is not a unit group");
                return "0";
            }
            return triggerVariableCode(g) + "[0]";
        }
        if (d->code.rfind("@prop ", 0) == 0) {
            const std::string structure = d->code.substr(6);
            const TriggerProperty* prop = triggerCallProperty(*d, c.args);
            if (!prop) {
                noProperty(c, *d);
                return "0";
            }
            const std::string ref = structure == "CUnit" ? unitRef(c, d->param("unit"), raw(c, *d, "unit")) : structure + "(" + value(c, *d, 0) + ")";
            const std::string member = memberOf(ref, prop->code);
            return prop->scale > 1 ? "(" + member + " / " + std::to_string(prop->scale) + ")" : member;
        }
        if (id == "val.resources") {
            const std::string pl = playerNumber(c, d->param("player"), raw(c, *d, "player")), res = raw(c, *d, "res");
            const std::string ore = "TrgPlayer(" + pl + ").mineral", gas = "TrgPlayer(" + pl + ").gas";  // eudplib's player structure
            return res == "Gas" ? gas : res == "OreAndGas" ? "(" + ore + " + " + gas + ")" : ore;
        }
        if (id == "val.deaths")
            return "dwread_epd(EPD(0x58A364) + 12 * " + tableIndex(value(c, *d, d->param("unit")), 228) + " + " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        if (id == "val.listitem") return listItem(c, *d);
        if (id == "val.max" || id == "val.min") {
            helpers.insert(id == "val.max" ? "max" : "min");
            return std::string(id == "val.max" ? "sd_max(" : "sd_min(") + arg(c, *d, "a") + ", " + arg(c, *d, "b") + ")";
        }
        if (id == "val.diff") {
            helpers.insert("diff");
            return "sd_diff(" + arg(c, *d, "a") + ", " + arg(c, *d, "b") + ")";
        }
        if (id == "val.clamp") {
            helpers.insert("clamp");
            return "sd_clamp(" + arg(c, *d, "a") + ", " + arg(c, *d, "low") + ", " + arg(c, *d, "high") + ")";
        }
        if (id == "val.playercount") {
            helpers.insert("playercount");
            return "sd_playerCount()";
        }
        if (id == "val.upgrade") return "bread(" + upgradeAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), value(c, *d, d->param("upgrade"))) + ")";
        if (id == "val.unitcount" || id == "val.kills")
            return std::string("dwread_epd(EPD(") + (id == "val.kills" ? "0x5878A4" : "0x582324") + ") + 12 * " + tableIndex(value(c, *d, d->param("unit")), 228) + " + " +
                   playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        // Game data read at its address (the layouts are the game's): the finished units of a type for each player, the
        // score screen's counts, the countdown timer, the start locations (x and y, 2 bytes each), the selections
        // (12 unit pointers for each player) and the damage of a damage type against a unit size (256: all of it).
        if (id == "val.unitcountdone")
            return "dwread_epd(EPD(0x584DE4) + 12 * " + tableIndex(value(c, *d, d->param("unit")), 228) + " + " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        if (id == "val.playerstat") return "dwread_epd(EPD(" + raw(c, *d, "stat") + ") + " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        if (id == "val.countdown") return "dwread(0x58D6F4)";
        if (id == "val.startx" || id == "val.starty") {  // (the game has these tables for Player 1 to Player 8)
            helpers.insert("startloc");
            return std::string(id == "val.startx" ? "sd_startX(" : "sd_startY(") + player8(c, *d) + ")";
        }
        if (id == "val.selcount") {
            helpers.insert("selection");
            return "sd_selCount(" + player8(c, *d) + ")";
        }
        if (id == "val.damagemult") {
            helpers.insert("damagemult");
            return "sd_damagePct(" + raw(c, *d, "dtype") + ", " + raw(c, *d, "size") + ")";
        }
        if (id == "val.locx" || id == "val.locy") {
            helpers.insert("locmid");
            return std::string(id == "val.locx" ? "sd_locX(" : "sd_locY(") + value(c, *d, d->param("where")) + ")";
        }
        if (id == "val.distance") {
            const std::string a = value(c, *d, d->param("a")), b = value(c, *d, d->param("b"));
            helpers.insert("distance");
            return "sd_distance(" + a + ", " + b + ")";
        }
        if (id == "val.countat") {  // EUD Editor's CountAtLoc: Bring at most n, 11 times
            helpers.insert("countat");
            return "sd_countAt(" + arg(c, *d, "player") + ", " + arg(c, *d, "unit") + ", " + arg(c, *d, "where") + ")";
        }
        if (id == "val.locdistance" || id == "val.locangle") {
            helpers.insert("locdist");
            return std::string(id == "val.locangle" ? "sd_locAngle(" : "sd_locDistance(") + arg(c, *d, "a") + ", " + arg(c, *d, "b") + ")";
        }
        if (id == "val.pointdistance") {
            helpers.insert("locdist");
            return "sd_pointDistance(" + arg(c, *d, "x1") + ", " + arg(c, *d, "y1") + ", " + arg(c, *d, "x2") + ", " + arg(c, *d, "y2") + ")";
        }
        if (d->code.empty()) {
            issue(TriggerIssue::Level::Error, &c, -1, d->title + ": this block cannot be built yet");
            return "0";
        }
        return fill(c, *d, d->code);
    }

    // One value as epScript, checked.
    // A unit type in the code: eudplib's name for it ($U("Zerg Zergling")), which reads better than the number and is
    // the same number in any expression. The number when eudplib has no name for it, or when the map gives the name to
    // another unit type (then the name could mean that one).
    // A per-player variable that holds `holds` (unit types, locations): the current player's value, else "".
    std::string perPlayerValue(const std::string& v, const char* holds) const {
        const auto it = vars.find(v);
        if (it == vars.end() || it->second->variable.holds != holds) return "";
        if (it->second->variable.kind == TriggerVariable::Kind::Number) return triggerVariableCode(v);  // (an own block's parameter)
        if (it->second->variable.kind != TriggerVariable::Kind::PerPlayer) return "";
        return triggerVariableCode(v) + "[getcurpl()]";
    }

    // A constant for a type: before a location or a unit type with its name.
    bool typedConstant(const std::string& v, const std::string& holds) const {
        const auto it = vars.find(v);
        return it != vars.end() && it->second->variable.kind == TriggerVariable::Kind::Constant && it->second->variable.holds == holds;
    }

    bool isFlag(const std::string& v) const {
        const auto it = vars.find(v);
        return it != vars.end() && it->second->variable.kind == TriggerVariable::Kind::Flag;
    }

    std::string unitCode(int n) const {
        if (n < 0 || n >= int(std::size(kEudUnitNames)) || !kEudUnitNames[n]) return std::to_string(n);
        const std::string name = kEudUnitNames[n];
        if (name == "None") return std::to_string(n);
        for (size_t u = 0; u < map.unitNames.size(); ++u)
            if (int(u) != n && map.unitNames[u] == name) return std::to_string(n);
        return "$U(\"" + name + "\")";
    }

    // An entry of a .dat in the code: eudplib's name for it (EncodeWeapon("Gauss Rifle")), the same number in any
    // expression; the number when eudplib has no name for it.
    static std::string datCode(const std::string& dat, int n) {
        struct Names {
            const char* dat;
            const char* const* names;
            size_t count;
            const char* encode;
        };
        static const Names all[] = {{"units", kEudUnitNames, std::size(kEudUnitNames), "$U"},
                                    {"weapons", kEudWeaponNames, std::size(kEudWeaponNames), "EncodeWeapon"},
                                    {"flingy", kEudFlingyNames, std::size(kEudFlingyNames), "EncodeFlingy"},
                                    {"sprites", kEudSpriteNames, std::size(kEudSpriteNames), "EncodeSprite"},
                                    {"images", kEudImageNames, std::size(kEudImageNames), "EncodeImage"},
                                    {"upgrades", kEudUpgradeNames, std::size(kEudUpgradeNames), "EncodeUpgrade"},
                                    {"techdata", kEudTechNames, std::size(kEudTechNames), "EncodeTech"},
                                    {"orders", kEudOrderNames, std::size(kEudOrderNames), "EncodeUnitOrder"},
                                    {"portdata", kEudPortraitNames, std::size(kEudPortraitNames), "EncodePortrait"}};
        for (const Names& t : all)
            if (dat == t.dat && n >= 0 && size_t(n) < t.count && t.names[n]) {
                std::string q;
                for (const char* ch = t.names[n]; *ch; ++ch) q += *ch == '"' || *ch == '\\' ? std::string("\\") + *ch : std::string(1, *ch);
                return std::string(t.encode) + "(\"" + q + "\")";
            }
        return std::to_string(n);
    }

    // A default value of a typed variable as code: a unit type or an entry by its name.
    std::string heldCode(const std::string& holds, int n) const {
        return holds == "UnitType" ? unitCode(n) : holds.rfind("Dat:", 0) == 0 ? datCode(holds.substr(4), n) : std::to_string(n);
    }

    // A typed variable where a value of another type goes ("spawn" holds a location, the block takes a unit type).
    void typedCheck(const TriggerCall& c, int i, const std::string& type, const std::string& v) {
        const auto it = vars.find(v.substr(0, v.find('[')));
        if (it == vars.end()) return;
        const std::string &holds = it->second->variable.holds, want = triggerPlayerType(type) ? "Player" : type == "UnitFilter" || type == "Dat:units" ? "UnitType" : type;
        const auto known = [](const std::string& x) {
            return x != "Number" && std::find(TriggerSet::variableTypes().begin(), TriggerSet::variableTypes().end(), x) != TriggerSet::variableTypes().end();
        };
        if (known(holds) && known(want) && holds != want)
            issue(TriggerIssue::Level::Warning, &c, i, it->first + " is for a " + triggerType(holds)->label + ". This value is a " + triggerType(want)->label);
    }

    // A new local variable (act.newvar): the blocks after it in its list, and in their lists, can use it.
    static bool variableName(const std::string& s) {
        return !s.empty() && identStart(s[0]) && std::all_of(s.begin(), s.end(), identChar) && s != "counter" && s != "current";
    }
    void addLocal(const TriggerCall& c, std::vector<std::string>& mine) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const std::string name = raw(c, *d, "name"), code = triggerVariableCode(name);
        if (!variableName(name) || vars.count(name)) return;  // (an error of the block)
        locals.push_back(TriggerSet::newParam(name, raw(c, *d, "type")));
        vars[name] = &locals.back(), mine.push_back(name);
        const bool unit = locals.back().variable.kind == TriggerVariable::Kind::Unit;
        paramList += ", " + code + (unit ? ": CUnit, " + code + "_gen" : ""), paramNames += ", " + code + (unit ? ", " + code + "_gen" : "");
    }

    std::string value(const TriggerCall& c, const TriggerDef& d, int i) {
        if (i < 0 || i >= int(d.params.size())) return "";
        const std::string typed = triggerCallType(d, c, i, vars);
        const bool held = typed != d.params[size_t(i)].type && !triggerCallProperty(d, c.args);  // its type is a variable's
        if (i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) {  // a value block
            const TriggerType* t = triggerType(typed);
            if (!(held && typed != "UnitRef") && !copiedProperty.count(&c) && (!t || (t->picker != TriggerPicker::Number && t->picker != TriggerPicker::DatEntry && t->picker != TriggerPicker::Unclear &&
                       !triggerPlayerType(t->name))))
                issue(TriggerIssue::Level::Error, &c, i, "A value from the game is a number. You cannot use it here");
            return valueBlock(c.argBlocks[size_t(i)][0]);
        }
        TriggerParam p = d.params[size_t(i)];
        const std::string v = i < int(c.args.size()) ? c.args[size_t(i)] : p.def;
        if (p.type.rfind("ValueOf:", 0) == 0) {  // the property's type and range
            const TriggerProperty* prop = triggerCallProperty(d, c.args);
            p.type = triggerParamType(d, c.args, i);
            if (prop) p.min = prop->min, p.max = prop->max;
            if (copiedProperty.count(&c)) p.type = "Number";
        }
        if (held) {
            p.type = typed;
            if (typed == "Player" && (v == "CurrentPlayer" || v == "getcurpl()" || (v.size() >= 2 && v[0] == 'P' && isNumber(v.substr(1))))) return playerNumber(c, i, v);
            if ((typed == "Location" && v == "0") || (typed == "UnitType" && v == "228")) return v;  // (no location, no unit type)
            if (typedConstant(v, typed) && vars.at(v)->variable.initial == (typed == "Location" ? "0" : typed == "UnitType" ? "228" : "-")) return triggerVariableCode(v);
            if (((typed == "Switch" && !v.empty()) || (typed == "Location" && locationIndex(v) < 0) || (typed == "UnitType" && unitId(v) < 0)) && !isNumber(v) && perPlayerValue(v, typed.c_str()).empty() &&
                !slotVariableText(vars, v, typed.c_str()))
                if (const TriggerExprResult r = gx(v); r.ok) return r.code;  // (a sum)
        }
        typedCheck(c, i, p.type, v);
        const TriggerType* t = triggerType(p.type);
        if (p.type == "UnitProperties") return unitPropsCode(v);
        if (p.type == "AIScript" && d.id == "act.ai" && std::find(map.aiAtLocation.begin(), map.aiAtLocation.end(), v) != map.aiAtLocation.end())
            issue(TriggerIssue::Level::Warning, &c, i,
                  "This AI script needs a location: use Run an AI script at a location");
        if (!t || t->picker == TriggerPicker::Unclear) {
            issue(TriggerIssue::Level::Info, &c, i, "\"" + p.name + "\" has no clear type yet (" + p.type + "). Type it as a number");
            const TriggerExprResult r = gx(v.empty() ? "0" : v);
            return r.ok ? r.code : "0";
        }
        switch (t->picker) {
        case TriggerPicker::Choice:
            if (p.type == "YesNo" && isFlag(v)) return triggerVariableCode(v);
            for (const auto& ch : t->choices)
                if (ch.code == v) {
                    if (p.type == "AIScript" && map.aiKeep != "all" && map.aiKeep != "auto" &&  // (a project script with the game script's id replaces it)
                        std::find(map.aiScripts.begin(), map.aiScripts.end(), aiscript::gameScriptId(v)) == map.aiScripts.end()) {
                        aiscript::Keep k = aiscript::Keep::All;
                        for (aiscript::Keep x : {aiscript::Keep::Used, aiscript::Keep::Melee, aiscript::Keep::Actions, aiscript::Keep::None})
                            if (map.aiKeep == aiscript::keepKey(x)) k = x;
                        if (!aiscript::keepsGameScript(k, v))
                            issue(TriggerIssue::Level::Error, &c, i,
                                  "The map's AI scripts leave out the game's script " + v + ". In the AI Scripts workspace, set Game scripts to All");
                    }
                    return p.type == "AIScript" ? quote(v) : v;
                }
            if (triggerPlayerType(t->name)) {  // a player as a number: a variable or an expression (Player 1 is 0)
                const TriggerExprResult r = gx(v.empty() ? "0" : v);
                if (r.ok) {
                    if (r.constant && (r.value < 0 || r.value > 26)) issue(TriggerIssue::Level::Error, &c, i, "Use a player number from 0 to 26 (Player 1 is 0)");
                    return r.code;
                }
                issue(TriggerIssue::Level::Error, &c, i, "\"" + v + "\" is not a player, a variable or a number");
                return "0";
            }
            if (p.type == "AIScript" && v.size() == 4) {  // an AI script of the project (the AI scripts workspace): its ID, as a number
                if (std::find(map.aiScripts.begin(), map.aiScripts.end(), v) == map.aiScripts.end())
                    issue(TriggerIssue::Level::Error, &c, i, "The project has no AI script with the ID " + v);
                uint32_t id = 0;
                for (int k = 0; k < 4; ++k) id |= uint32_t(uint8_t(v[size_t(k)])) << (8 * k);
                return std::to_string(id);
            }
            issue(TriggerIssue::Level::Error, &c, i, "\"" + v + "\" is not a " + t->label);
            return v;
        case TriggerPicker::Number: {
            const TriggerExprResult r = gx(v.empty() ? "0" : v);
            if (!r.ok) {
                issue(TriggerIssue::Level::Error, &c, i, r.error);
                return "0";
            }
            if (r.constant && p.max >= p.min && (r.value < p.min || r.value > p.max))
                issue(TriggerIssue::Level::Error, &c, i, "Use a value from " + std::to_string(p.min) + " to " + std::to_string(p.max));
            return r.code;
        }
        case TriggerPicker::Sound:
            if (v.empty()) issue(TriggerIssue::Level::Error, &c, i, "Select a sound");
            else if (map.known && std::find(map.sounds.begin(), map.sounds.end(), v) == map.sounds.end() &&
                     !(map.gameSounds && std::any_of(map.gameSounds->begin(), map.gameSounds->end(), [&](const std::string& g) {
                         return std::equal(g.begin(), g.end(), v.begin(), v.end(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
                     })))
                issue(TriggerIssue::Level::Warning, &c, i, "The map has no sound " + v);
            return quote(v);
        case TriggerPicker::MusicTrack:
        case TriggerPicker::DotImage:
        case TriggerPicker::Picture: {  // the item's place in the project's list (the generated modules list them in that order)
            const bool track = t->picker == TriggerPicker::MusicTrack;
            const bool picture = t->picker == TriggerPicker::Picture;
            const std::vector<std::string>& names = track ? map.musicTracks : picture ? map.pictures : map.dotImages;
            const auto it = std::find(names.begin(), names.end(), v);
            if (v.empty()) issue(TriggerIssue::Level::Error, &c, i, track ? "Select a music track" : picture ? "Select a picture" : "Select a dot image");
            else if (it == names.end())
                issue(TriggerIssue::Level::Error, &c, i,
                      std::string(track ? "The project has no music track \"" : picture ? "The project has no picture \"" : "The project has no dot image \"") + v + (picture ? "\". Add it on the Elements tab" : "\". Add it in the Assets workspace"));
            else return std::to_string(it - names.begin());
            return "0";
        }
        case TriggerPicker::Trigger: {
            const auto it = definitions.find(v);
            if (v.empty()) issue(TriggerIssue::Level::Error, &c, i, "Select a trigger");
            else if (it == definitions.end()) issue(TriggerIssue::Level::Error, &c, i, "There is no trigger in Definitions with the name " + v);
            else if (!it->second->enabled) issue(TriggerIssue::Level::Error, &c, i, v + " is off. Turn it on, or select another trigger");
            else {
                if (trigger) runs[trigger].insert(it->second);
                return fnOf[it->second];
            }
            return "";
        }
        case TriggerPicker::Text: return quote(v);
        case TriggerPicker::Code: return v;
        case TriggerPicker::Button: {  // eight numbers, as the button's fields are in memory
            std::vector<std::string> f;
            std::stringstream ss(v);
            for (std::string x; std::getline(ss, x, ',');) f.push_back(x.empty() ? "0" : x);
            if (f.size() != 8 || !std::all_of(f.begin(), f.end(), [](const std::string& x) { return isNumber(x); })) {
                issue(TriggerIssue::Level::Error, &c, i, "Set up the button");
                return "1, 0, 0, 0, 0, 0, 0, 0";
            }
            std::string out;
            for (size_t k = 0; k < f.size(); ++k) out += (k ? ", " : "") + f[k];
            return out;
        }
        case TriggerPicker::UnitType:
        case TriggerPicker::UnitFilter: {
            if (const std::string pp = perPlayerValue(v, "UnitType"); !pp.empty()) return pp;  // a per-player unit type (GH#108)
            static const std::map<std::string, int> filters = {{"Any unit", 229}, {"Men", 230}, {"Buildings", 231}, {"Factories", 232}};
            int group = -1;
            if (auto f = filters.find(v); f != filters.end()) group = f->second;
            if (isNumber(v) && std::atoi(v.c_str()) >= 229 && std::atoi(v.c_str()) <= 232) group = std::atoi(v.c_str());
            if (group >= 0) {
                if (t->picker == TriggerPicker::UnitType) issue(TriggerIssue::Level::Error, &c, i, "This is a group of units. Select one unit type");
                return unitCode(group);
            }
            if (isNumber(v)) {
                const int n = std::atoi(v.c_str());
                if (map.known && (n < 0 || n >= int(map.unitNames.size()))) issue(TriggerIssue::Level::Error, &c, i, "There is no unit type " + v);
                return unitCode(n);
            }
            const int id = typedConstant(v, "UnitType") ? -1 : unitId(v);  // a name: files from before version 3
            if (id < 0) {
                // A number variable or a player array's item (hero[2]: Player 3's) that holds a unit type (GitHub #140).
                if (slotVariableText(vars, v, "UnitType")) {
                    const TriggerExprResult r = gx(v);
                    if (!r.ok) return issue(TriggerIssue::Level::Error, &c, i, r.error), "0";
                    if (!r.constant) return r.code;
                    if (t->picker == TriggerPicker::UnitType && r.value >= 229 && r.value <= 232)
                        issue(TriggerIssue::Level::Error, &c, i, "This is a group of units. Select one unit type");
                    else if (map.known && (r.value < 0 || r.value >= (long long)map.unitNames.size()))
                        issue(TriggerIssue::Level::Error, &c, i, "There is no unit type " + std::to_string(r.value));
                    return unitCode(int(r.value));
                }
                if (map.known) issue(TriggerIssue::Level::Error, &c, i, "There is no unit type with the name " + v);
                return quote(v);
            }
            return unitCode(id);
        }
        case TriggerPicker::Location: {
            if (const std::string pp = perPlayerValue(v, "Location"); !pp.empty()) return pp;  // a per-player location (GH#108)
            if (isNumber(v)) {
                const int n = std::atoi(v.c_str());
                if (n < 1 || n > 255) issue(TriggerIssue::Level::Error, &c, i, "Use a location from 1 to 255");
                else if (map.known && (size_t(n) > map.locations.size() || map.locations[size_t(n - 1)].empty()))
                    issue(TriggerIssue::Level::Error, &c, i, "The map has no location " + v);
                return std::to_string(n);
            }
            const int li = typedConstant(v, "Location") ? -1 : locationIndex(v);  // a name: files from before version 3
            if (li < 0) {
                if (slotVariableText(vars, v, "Location")) {  // a number variable, or an item of a list, that holds a location's number
                    const TriggerExprResult r = gx(v);
                    if (!r.ok) return issue(TriggerIssue::Level::Error, &c, i, r.error), "0";
                    if (r.constant && (r.value < 1 || r.value > 255)) issue(TriggerIssue::Level::Error, &c, i, "Use a location from 1 to 255");
                    return r.code;
                }
                if (map.known) issue(TriggerIssue::Level::Error, &c, i, v.empty() ? "Select a location" : "The map has no location " + v);
                return quote(v);
            }
            return std::to_string(li + 1);
        }
        case TriggerPicker::Switch: {
            if (const std::string pp = perPlayerValue(v, "Switch"); !pp.empty()) return pp;  // (a variable: 0 to 255)
            if (slotVariableText(vars, v, "Switch")) {  // (a constant, an item)
                const TriggerExprResult r = gx(v);
                if (!r.ok) issue(TriggerIssue::Level::Error, &c, i, r.error);
                return r.ok ? r.code : "0";
            }
            const int n = std::atoi(v.c_str());
            if (n < 1 || n > 256) issue(TriggerIssue::Level::Error, &c, i, "Use a switch from 1 to 256");
            return std::to_string(std::clamp(n, 1, 256) - 1);
        }
        case TriggerPicker::UnitRef: return unitRef(c, i, v);
        case TriggerPicker::Variable: return target(c, i, p.type, v);
        case TriggerPicker::DatEntry: {
            const TriggerExprResult r = gx(v.empty() ? "0" : v);
            if (!r.ok) {
                issue(TriggerIssue::Level::Error, &c, i, r.error);
                return "0";
            }
            if (r.constant && t->count > 0 && (r.value < 0 || r.value >= t->count))
                issue(TriggerIssue::Level::Error, &c, i, "Use a value from 0 to " + std::to_string(t->count - 1));
            if (r.constant && isNumber(v)) return datCode(t->of, int(r.value));  // a number as it is: the entry's name
            return r.code;
        }
        case TriggerPicker::Property:
            if (v.rfind(TriggerDef::kOwnParam, 0) == 0) issue(TriggerIssue::Level::Error, &c, i, "There is no parameter with the name " + v.substr(1) + " for a " + t->label);
            else if (!triggerProperty(t->of, v)) issue(TriggerIssue::Level::Error, &c, i, "A " + triggerStructureLabel(t->of) + " has no property " + v);
            return v;
        case TriggerPicker::Unclear: break;
        }
        return v;
    }

    // A picked unit is found by type, owner and position: a second unit with all three the same cannot be told apart.
    void twinCheck(uint32_t serial, const TriggerCall* c, int i) {
        const auto it = std::find_if(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; });
        if (it == map.units.end()) return;
        for (const auto& u : map.units)
            if (u.serial != serial && u.type == it->type && u.owner == it->owner && u.x == it->x && u.y == it->y) {
                issue(TriggerIssue::Level::Warning, c, i,
                      "Unit #" + std::to_string(u.serial) + " has the same type, owner and position. Move one of them, or the triggers can find the wrong unit");
                return;
            }
    }

    // A unit variable in a value: its code and its generation's, to read or to set. One for each player: the current
    // player's, or another player's by its index (hero[2]: Player 3's). No code: `problem` says why.
    struct UnitVariable {
        const TriggerVariable* var = nullptr;
        std::string name, code, gen, problem;
    };
    UnitVariable unitVariable(const std::string& v) {
        UnitVariable u;
        const size_t b = v.find('[');
        const bool indexed = b != std::string::npos && v.back() == ']';
        u.name = indexed ? v.substr(0, b) : v;
        const auto it = vars.find(u.name);
        if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::Unit) return u.problem = v.empty() ? "Select a unit" : u.name + " is not a unit variable", u;
        const std::string code = triggerVariableCode(u.name);
        u.var = &it->second->variable;
        if (!u.var->unitEachPlayer) {
            if (indexed) return u.problem = u.name + " is one unit, not one for each player", u;
            return u.code = code, u.gen = code + "_gen", u;
        }
        std::string player = "getcurpl()";
        if (indexed) {
            const TriggerExprResult r = gx(v.substr(b + 1, v.size() - b - 2));
            if (!r.ok) return u.problem = r.error, u;
            if (r.constant && (r.value < 0 || r.value > 7)) return u.problem = "Use a player from 0 to 7", u;
            player = r.constant ? r.code : checkIndex(r.code, 8);
        }
        return u.code = code + "[" + player + "]", u.gen = code + "_gen[" + player + "]", u;
    }
    // The generation that goes with a unit value, when it has one: a variable's, or a picked unit's.
    std::string unitGen(const std::string& v) {
        if (!v.empty() && v[0] == '@') return "pu_" + std::to_string(std::strtoul(v.c_str() + 1, nullptr, 10)) + "_gen";
        return unitVariable(v).gen;
    }

    // A unit variable's code (unitVariable) as a unit: the array of one for each player holds numbers.
    std::string unitRead(const std::string& v, const std::string& code) {
        const UnitVariable u = unitVariable(v);
        return u.var && u.var->unitEachPlayer ? "CUnit(" + code + ")" : code;
    }

    // The generation to keep with a unit value: the variable's own, else the unit's now.
    std::string unitGenNow(const TriggerCall& c, int i, const std::string& v) {
        if (v == "the next created unit") return "(CUnit.from_next().uniquenessIdentifier + 1) & 0xFF";
        const std::string gen = unitGen(v);
        return gen.empty() ? unitRef(c, i, v) + ".uniquenessIdentifier" : gen;
    }

    // A condition's code: the unit (u, unitRef's text for v) is there and does not die. A variable's unit is also the one it kept.
    std::string unitLives(const std::string& u, const std::string& v) {
        const std::string gen = unitGen(v);
        if (gen.empty()) return u + ".order != 0";
        return u + " != 0 && " + u + ".order != 0 && " + u + ".uniquenessIdentifier == " + gen;
    }

    std::string unitAddr(const std::string& ref) {  // the address of a unit (unitRef's text)
        helpers.insert("unitptr");
        return "sd_unitPtr(" + ref + ")";
    }

    std::string unitRef(const TriggerCall& c, int i, const std::string& v) {
        if (v == "the next created unit") return "CUnit.from_next()";  // the slot the next new unit takes
        if (v == "the unit") {
            if (!unitLoops) issue(TriggerIssue::Level::Error, &c, i, "\"the unit\" has a value only in For each unit, or in a command card button whose target is a unit");
            return "cu" + std::to_string(std::max(1, unitLoops));
        }
        if (!v.empty() && v[0] == '@') {
            const uint32_t serial = uint32_t(std::strtoul(v.c_str() + 1, nullptr, 10));
            if (map.known && std::none_of(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; }))
                issue(TriggerIssue::Level::Error, &c, i, "The selected unit is not on the map now");
            pickedUnits.insert(serial);
            twinCheck(serial, &c, i);
            return "pu_" + std::to_string(serial);
        }
        const UnitVariable u = unitVariable(v);
        if (u.code.empty()) {
            issue(TriggerIssue::Level::Error, &c, i, u.problem);
            return "CUnit(0)";
        }
        for (const auto& [player, start] : defaultUnits(*u.var)) {
            const uint32_t serial = uint32_t(std::strtoul(start.c_str() + 1, nullptr, 10));
            if (map.known && std::none_of(map.units.begin(), map.units.end(), [&](const auto& x) { return x.serial == serial; }))
                issue(TriggerIssue::Level::Warning, &c, i, "The default value of " + u.name + " is a unit on the map. That unit is not on the map now");
        }
        return u.var->unitEachPlayer ? "CUnit(" + u.code + ")" : u.code;  // (one unit: declared as a CUnit)
    }

    // An assignment's target: a number (or an array or per-player value), a flag, or a unit variable.
    std::string target(const TriggerCall& c, int i, const std::string& type, const std::string& v) {
        std::string name = v, index;
        if (const size_t b = v.find('['); b != std::string::npos && !v.empty() && v.back() == ']') name = v.substr(0, b), index = v.substr(b + 1, v.size() - b - 2);
        while (!name.empty() && name.back() == ' ') name.pop_back();
        auto it = vars.find(name);
        if (it == vars.end()) {
            issue(TriggerIssue::Level::Error, &c, i, v.empty() ? "Select a variable" : "There is no variable with the name " + name);
            return "0";
        }
        const TriggerVariable& var = it->second->variable;
        const std::string code = triggerVariableCode(name);
        auto wrong = [&](const char* want) {
            issue(TriggerIssue::Level::Error, &c, i, name + (var.kind == TriggerVariable::Kind::Drawing ? std::string(" is an element") : std::string(" is a ") + TriggerVariable::kindLabel(var.kind)) +
                                                               (std::string_view(want) == "element" ? ". Use an " : ". Use a ") + want + " here");
            return code;
        };
        if (type == "Flag" || type == "FlagTarget") return var.kind == TriggerVariable::Kind::Flag ? code : wrong("flag");
        if (type == "MenuTarget") return var.kind == TriggerVariable::Kind::Menu ? code : wrong("text menu");
        if (type == "DrawingTarget") return var.kind == TriggerVariable::Kind::Drawing ? code : wrong("element");
        if (type == "CardTarget") return var.kind == TriggerVariable::Kind::Card ? code : wrong("command card");
        if (type == "TimerTarget") return var.kind == TriggerVariable::Kind::Timer ? code : wrong("timer");
        if (type == "EffectTarget") return var.kind == TriggerVariable::Kind::Effect ? code : wrong("effect");
        if (type == "UnitTarget") {
            if (var.kind != TriggerVariable::Kind::Unit) return wrong("unit variable");
            const UnitVariable u = unitVariable(v);
            if (u.code.empty()) issue(TriggerIssue::Level::Error, &c, i, u.problem);
            return u.code.empty() ? code : u.code;
        }
        if (var.kind == TriggerVariable::Kind::Constant) {
            issue(TriggerIssue::Level::Error, &c, i, name + " is a constant. You cannot change it");
            return code;
        }
        if (type == "ListTarget")
            return var.kind == TriggerVariable::Kind::Array || var.kind == TriggerVariable::Kind::PerPlayer ? code : wrong("list or player array");
        if (var.kind == TriggerVariable::Kind::Number) return index.empty() ? code : wrong("number (without [ ])");
        if (var.kind == TriggerVariable::Kind::PerPlayer || var.kind == TriggerVariable::Kind::Array) {
            if (index.empty() && var.kind == TriggerVariable::Kind::Array) return wrong("value: name[index]");
            if (index.empty()) return code + "[getcurpl()]";
            const TriggerExprResult r = gx(index);
            if (!r.ok) issue(TriggerIssue::Level::Error, &c, i, r.error);
            if (r.ok && r.constant && (r.value < 0 || r.value >= triggerListSize(var, vars)))
                issue(TriggerIssue::Level::Error, &c, i, name + " has " + std::to_string(triggerListSize(var, vars)) + " items");
            return code + "[" + (!r.ok ? std::string("0") : r.constant ? r.code : checkIndex(r.code, triggerListSize(var, vars))) + "]";
        }
        return wrong("number");
    }

    // A block's own template, filled.
    std::string fill(const TriggerCall& c, const TriggerDef& d, const std::string& tmpl) {
        std::string out;
        for (size_t i = 0; i < tmpl.size();) {
            if (tmpl[i] == '{') {
                const size_t end = tmpl.find('}', i);
                const bool number = end != std::string::npos && tmpl[i + 1] == '#';  // {#player}: a player as a number (P1 is 0)
                const int pi = end == std::string::npos ? -1 : d.param(tmpl.substr(i + 1 + number, end - i - 1 - number));
                if (pi >= 0) {
                    out += number ? playerNumber(c, pi, raw(c, d, d.params[size_t(pi)].name.c_str())) : checkedValue(c, d, pi);
                    i = end + 1;
                    continue;
                }
            }
            out += tmpl[i++];
        }
        return out;
    }

    std::string arg(const TriggerCall& c, const TriggerDef& d, const char* name) { return value(c, d, d.param(name)); }

    // The game counts the units again for a leaderboard of units owned: on the computers that show another one, it does not.
    void boardsCheck(const TriggerCall& c) {
        if (!boardOfOne || !(boardOfUnits || map.classicUnitBoards) || std::exchange(boardsTold, true)) return;
        issue(TriggerIssue::Level::Warning, &c, -1, "The map has a leaderboard of units and a leaderboard for only some players. Together they can desync the game. Show all leaderboards to all players, or remove the leaderboards of units");
    }

    // A leaderboard for one player: its settings (0x58D70C), on this player's computer only: sd_board
    // checks that, so each computer makes the values (a random number in a goal). Not the leaderboards of units owned:
    // the game counts the units for them again, in the table that conditions read.
    std::string boardFor(const TriggerCall& c, const TriggerDef& d, const std::string& label) {
        helpers.insert("board");
        boardOfOne = true, boardsCheck(c);
        if (raw(c, d, "to") == "current" && noCurrentPlayer())
            issue(TriggerIssue::Level::Warning, &c, d.param("to"), "\"the current player\" has a value only in For each player");
        const bool goal = d.id.rfind("act.lb.goal", 0) == 0;
        const std::string kind = d.id.substr(goal ? 11 : 7);
        const int type = kind == "greed" ? 40 : (kind == "resources" ? 19 : kind == "kills" ? 20 : 21) + (goal ? 16 : 0);
        std::string what = "0";
        if (kind == "resources") what = "EncodeResource(" + arg(c, d, "res") + ")";
        else if (kind == "kills") what = arg(c, d, "unit");
        else if (kind == "score") what = "EncodeScore(" + arg(c, d, "score") + ")";
        return "sd_board(" + std::to_string(type) + ", " + what + ", " + (d.param("n") >= 0 ? arg(c, d, "n") : std::string("0")) + ", " +
               (!label.empty() && label[0] == '"' ? "$T(" + label + ")" : label) + ");";
    }
    // A block's "to" is all players: not one of them, and not a value block (its text is then still the one from before, "all").
    static bool toAll(const TriggerCall& c, const TriggerDef& d) {
        const int pi = d.param("to");
        if (pi >= 0 && size_t(pi) < c.argBlocks.size() && !c.argBlocks[size_t(pi)].empty()) return false;
        const std::string to = raw(c, d, "to");
        return to == "all" || to.empty();
    }
    static std::string raw(const TriggerCall& c, const TriggerDef& d, const char* name) {
        const int pi = d.param(name);
        return pi >= 0 && pi < int(c.args.size()) ? c.args[size_t(pi)] : std::string();
    }

    // The part of a drawing that a block names (drawing/part): its number, -1 with an error.
    int drawnPart(const TriggerCall& c, const TriggerDef& d, const char* param, bool button) {
        const std::string ref = raw(c, d, param);
        const int i = d.param(param);
        if (ref.empty()) return issue(TriggerIssue::Level::Error, &c, i, button ? "Select a button" : "Select a label"), -1;
        const auto it = drawings.partOf.find(ref);
        const TriggerCall* part = it == drawings.partOf.end() ? nullptr : drawnBlock(ref);
        std::string shown = ref;
        if (const size_t at = shown.find('/'); at != std::string::npos) shown.replace(at, 1, ": ");
        if (!part || (button && part->def != "act.drawbutton")) return issue(TriggerIssue::Level::Error, &c, i, std::string(button ? "There is no button " : "There is no label ") + shown), -1;
        return it->second;
    }
    const TriggerCall* drawnBlock(const std::string& ref) const {
        for (const DrawPlan::Drawing& g : drawings.drawings)
            for (const TriggerCall& c : g.node->actions)
                if (const TriggerDef* d = c.enabled && drawBlock(c.def) ? TriggerDef::find(c.def) : nullptr; d && d->param("name") >= 0 && g.node->name + "/" + raw(c, *d, "name") == ref) return &c;
        return nullptr;
    }
    const DrawFont* drawnFont(const std::string& ref) const {
        const TriggerCall* c = drawnBlock(ref);
        const int size = c ? std::atoi(raw(*c, *TriggerDef::find(c->def), "font").c_str()) : 0;
        return art && art->fonts.count(size) ? &art->fonts.at(size) : nullptr;
    }
    int saidLoops = 0;  // (each has its own variables)

    // A part of a drawing, in the drawing's function (every computer makes the text; the player's own computer draws it).
    bool differed = false;                    // a value since this was set to false can be another one on each computer
    std::map<std::string, const TriggerCall*> differLabels;  // the labels that a trigger gives such a text
    std::set<const TriggerNode*> localSet;                   // the variables that a Run local block changes
    std::map<std::string, std::set<const TriggerNode*>> labelVars;  // the variables in the texts that triggers give each label
    // The variables (also lists and timers) that code reads.
    std::set<const TriggerNode*> varsIn(const std::string& code) const {
        std::set<const TriggerNode*> out;
        std::string word;
        for (size_t i = 0; i <= code.size(); ++i) {
            if (i < code.size() && identChar(code[i])) {
                word += code[i];
                continue;
            }
            if (word.rfind("v_", 0) == 0)
                if (const auto it = vars.find(word.substr(2)); it != vars.end()) out.insert(it->second);
            word.clear();
        }
        return out;
    }
    void localSets(const TriggerCall& c, const TriggerDef& d) {  // in a Run local block: what it changes
        for (const char* target : {"var", "flag", "list", "timer"})
            if (d.param(target) >= 0) {
                const std::string v = raw(c, d, target);
                if (const auto it = vars.find(v.substr(0, v.find('['))); it != vars.end()) localSet.insert(it->second);
            }
    }
    // Show an element permanently outside For each player: a value of the current player in the element.
    void stayPlayer(const TriggerCall& c, const TriggerDef& d, const TriggerNode& e) {
        if (playerLoops) return;
        const size_t told = issues.size();
        std::string code;
        const bool own = std::exchange(inDefinition, false);  // (an own block asks for For each player only when there is such a value)
        for (const TriggerCall& part : e.actions)
            if (const TriggerDef* p = part.enabled && drawBlock(part.def) && part.def != "act.drawbutton" ? TriggerDef::find(part.def) : nullptr) code += drawPart(part, *p, 0, "", true);
        const bool player = std::any_of(issues.begin() + std::ptrdiff_t(told), issues.end(), [](const TriggerIssue& i) { return i.message.find("the current player") != std::string::npos; }) || code.find("getcurpl()") != std::string::npos;
        issues.resize(told);
        inDefinition = own;
        if (player && noCurrentPlayer()) issue(TriggerIssue::Level::Warning, &c, d.param("drawing"), e.name + " has a value of the current player, which there is only in For each player");
    }
    std::string drawPart(const TriggerCall& c, const TriggerDef& d, int number, const std::string& ref, bool whole = false) {  // `ref`: drawing/part; `whole`: also what never changes
        const DrawUse u = drawUse(c, d, art, vars);
        // (what never changes of it is made at map start: DrawPlan::Still)
        const DrawPlan::Still still = !whole && size_t(number) < drawings.still.size() ? drawings.still[size_t(number)] : DrawPlan::Still{};
        const std::string at = std::to_string(number) + ", ",
                          end = (still.words.empty() ? arg(c, d, "x") : std::to_string(std::atoi(raw(c, d, "x").c_str()) + still.shift)) + ", " + arg(c, d, "y") + ", " + std::to_string(u.picture.outline) + ");\n";
        const auto size = [&](const char* message) {  // (the shape is made when the map is built)
            for (const auto& [name, most] : {std::pair{"w", 200}, std::pair{"h", 100}})
                if (const int i = d.param(name); i >= 0) {
                    const std::string v = raw(c, d, name);
                    const bool block = i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty();
                    if (block || !isNumber(v) || std::atoi(v.c_str()) < 1 || std::atoi(v.c_str()) > most) issue(TriggerIssue::Level::Error, &c, i, message);
                }
        };
        if (!u.button && !drawTextBlock(d.id)) {
            if (d.id == "act.drawicon" && (u.icon < 0 || (art && !art->icons.empty() && size_t(u.icon) >= art->icons.size()))) return issue(TriggerIssue::Level::Error, &c, d.param("icon"), "Select an icon"), "";
            size("A box is 1 to 200 pixels wide and 1 to 100 pixels high, and a variable cannot set its size");
            return "sd_draw.sd_drawBitmap(" + at + std::to_string(drawings.iconOf(u)) + ", " + end;
        }
        const std::string text = raw(c, d, "text");
        if (text.empty() && u.badge < 0) issue(TriggerIssue::Level::Error, &c, d.param("text"), u.button ? "Type a text, or select an icon" : "Type a text");
        auto words = triggerTextParts(text);
        if (std::any_of(words.begin(), words.end(), [](const auto& p) { return p.kind == TriggerTextPart::Kind::Words && std::any_of(p.text.begin(), p.text.end(), [](char ch) { return ch < 0 || ch > 126 || ch == '\n'; }); }))
            issue(TriggerIssue::Level::Warning, &c, d.param("text"), "Drawn text is one line of English letters, digits and signs. The other characters do not show");
        if (!still.words.empty()) words[0].text.erase(0, still.words.size());
        // The words as the game gets them: letters that fit together are nearer.
        const DrawFont* font = art && art->fonts.count(u.font) ? &art->fonts.at(u.font) : nullptr;
        std::string plain;
        for (auto& p : words)
            if (p.kind == TriggerTextPart::Kind::Words) p.text = drawLetters(p.text, font), plain += p.text;
        const std::string ready = triggerTextJoin(words);
        std::string fmt, values, before, make;
        formatText(c, d, fmt, values, before, &ready);
        if (u.values) fxRoom = std::max(fxRoom, textRoom(text)), make = before + "sprintf(sd_drawNew, " + quote(fmt) + values + ");\n";
        std::string shows = u.values ? "sd_drawNew" : "Db(" + quote(plain) + ")";
        if (const int said = drawings.saidOf(ref); said >= 0) shows = "sd_draw.sd_drawSaid(" + std::to_string(said) + ", " + shows + ")";
        if (u.button) {
            size("A button is 1 to 200 pixels wide and 1 to 100 pixels high, and a variable cannot set its size");
            const DrawShape* icon = art && u.badge >= 0 && size_t(u.badge) < art->icons.size() ? &art->icons[size_t(u.badge)] : nullptr;
            if (u.badge >= 0 && art && !art->icons.empty() && !icon) return issue(TriggerIssue::Level::Error, &c, d.param("icon"), "Select an icon"), "";
            const int edge = u.frame ? 2 : 0, line = font && !text.empty() && u.badgeTop ? font->line : 0;
            int wide = 0, high = 0;  // what shows of the icon: it is in the middle of its frame, which can be larger than the button
            for (int y = 0; icon && y < icon->height; ++y)
                for (int x = 0; x < icon->width; ++x)
                    if (icon->at(x, y) > 1) wide = std::max(wide, std::abs(2 * x + 1 - icon->width) + 1), high = std::max(high, std::abs(2 * y + 1 - icon->height) + 1);
            if (icon && (wide + edge > u.boxWidth || (line ? icon->height + line : high) > u.boxHeight))
                issue(TriggerIssue::Level::Warning, &c, d.param("h"), "The icon does not fit in the button. Make the button larger");
            else if (font && !u.values && drawTextShape(u.sample, *font).width > u.boxWidth - (u.frame ? 4 : 0) - (icon && !u.badgeTop ? icon->width + 5 - edge : 0))
                issue(TriggerIssue::Level::Warning, &c, d.param("w"), "The text is wider than the button. Make the button wider, or select a smaller font");
            const auto looks = [](const DrawPicture& p) { return std::to_string(int(p.looks[0]) << 4 | int(p.looks[1]) << 8 | int(p.looks[2]) << 12); };
            return make + "sd_draw.sd_drawButton(" + at + shows + ", " + std::to_string(drawings.fontOf(u.font)) + ", " +
                   looks(u.picture) + ", " + looks(u.over) + ", " + std::to_string(u.frame) + ", " + std::to_string(int(u.key)) + ", " + std::to_string(drawings.badgeOf(u) * 2 + (drawings.badgeOf(u) && u.badgeTop)) + ", " + std::to_string(u.boxWidth) + ", " + std::to_string(u.boxHeight) + ", " + end;
        }
        return make + "sd_draw.sd_drawText(" + at + shows + ", " + std::to_string(drawings.fontOf(u.font)) + ", " + std::to_string(int(u.picture.looks[0])) + ", " + end;
    }

    void blockChecks(const TriggerCall& c, const TriggerDef& d) {
        // (Victory, Defeat: their "who" value has its own warning when it is the current player outside For each player)
        if (d.has("cp") && d.param("who") < 0 && noCurrentPlayer())
            issue(TriggerIssue::Level::Warning, &c, -1, d.title + " acts for the current player. Put it in For each player");
        if (d.has("local") && raw(c, d, "to") == "current" && noCurrentPlayer())
            issue(TriggerIssue::Level::Warning, &c, d.param("to"), "\"the current player\" has a value only in For each player");
        if (d.has("blocking"))
            issue(TriggerIssue::Level::Warning, &c, -1,
                  "The actions after " + d.title + " do not wait for it: in an EUD trigger, they run immediately. For a delay, use a timer");
        if (d.has("memory")) {
            issue(TriggerIssue::Level::Info, &c, -1, "Reads or writes game memory at an address. Remastered permits only some addresses");
            const std::string a = d.param("addr") < 0 ? std::string() : raw(c, d, "addr");
            char* end = nullptr;
            const unsigned long long addr = a.empty() ? 0 : std::strtoull(a.c_str(), &end, 0);
            if (end && *end == 0)
                if (const std::string what = stopsMapMemory(uint32_t(addr)); !what.empty()) {
                    char m[200];
                    std::snprintf(m, sizeof m, "0x%06llX is %s. A read or a write there stops the map in StarCraft: Remastered", addr, what.c_str());
                    issue(TriggerIssue::Level::Warning, &c, d.param("addr"), m);
                } else if (!a.empty() && eudRefusesAddress(uint32_t(addr))) {
                    char m[200];
                    std::snprintf(m, sizeof m, "StarCraft: Remastered does not permit address 0x%06llX. The map stops there with an EUD error", addr);
                    issue(TriggerIssue::Level::Warning, &c, d.param("addr"), m);
                }
        }
        differed |= d.has("differs");
        if (d.has("differs") && !localDepth)
            issue(TriggerIssue::Level::Warning, &c, -1,
                  d.title + " is not the same on each computer. Use it in Run local block, or only for what a player sees or hears: if it changes the game, the game desyncs");
        if (d.id == "cond.pname") {
            const std::string p = raw(c, d, "player");
            const int pi = d.param("player");
            const bool block = pi >= 0 && pi < int(c.argBlocks.size()) && !c.argBlocks[size_t(pi)].empty();
            // (a variable or a value: one player, as a number)
            const bool number = block || (!p.empty() && !playerGroupName(p) && !(p[0] == 'P' && p.size() >= 2 && std::isdigit(static_cast<unsigned char>(p[1]))));
            if (!number && !(p == "CurrentPlayer" || (p.size() == 2 && p[0] == 'P' && p[1] >= '1' && p[1] <= '8')))
                issue(TriggerIssue::Level::Error, &c, d.param("player"), "Use Player 1 to Player 8, or the current player");
        }
        if ((d.id == "cond.elapsed" || d.id == "cond.countdown") && raw(c, d, "cmp") == "Exactly")
            issue(TriggerIssue::Level::Warning, &c, d.param("cmp"), "Triggers do not run each second, so they can miss Exactly. Use At least or At most");
        for (size_t i = 0; i < d.params.size() && i < c.args.size(); ++i)
            if ((d.params[i].type == "Player" || d.params[i].type == "PlayerGroup") && c.args[i] == "CurrentPlayer" && !d.own &&  // (an own block's player: playerNumber looks at it)
                !(i < c.argBlocks.size() && !c.argBlocks[i].empty()) && noCurrentPlayer())  // (a value block in its place: that value)
                issue(TriggerIssue::Level::Warning, &c, int(i), "\"the current player\" has a value only in For each player");
    }

    std::string conditions(const std::vector<TriggerCall>& list, const char* join) {
        std::string out;
        for (const auto& c : list) {
            if (!c.enabled) continue;
            const std::string e = condition(c);
            if (!e.empty()) out += (out.empty() ? "" : std::string(" ") + join + " ") + e;
        }
        return out;
    }

    std::string condition(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const std::string outer = curTitle;
        const TriggerCall* const outerCall = std::exchange(curCall, &c);
        curTitle = d ? d->title : c.def;
        std::string body = conditionBody(c);
        if (d && d->param("who") >= 0) {  // as another player: a function sets the current player around it
            const std::string who = raw(c, *d, "who"), expr = whoExpr(c, *d);
            if (!expr.empty() || (!who.empty() && who != "CurrentPlayer")) {
                const bool player = !expr.empty() || (who.size() >= 2 && who[0] == 'P' && std::isdigit(static_cast<unsigned char>(who[1])) &&
                                                      std::atoi(who.c_str() + 1) >= 1 && std::atoi(who.c_str() + 1) <= 12);
                if (!player) issue(TriggerIssue::Level::Error, &c, d->param("who"), d->title + " accepts the current player or Player 1 to Player 12");
                else {
                    // The player goes in as the function's value, so a value of the trigger (a loop's player) is read where it is.
                    const std::string fn = "sd_as" + std::to_string(++endLoops);
                    asPlayerFns += mark(c, "function " + fn + "(p" + paramList + ") {  // " + d->title + "\n    const cp = getcurpl();\n    setcurpl(p);\n    var r = 0;\n    if (" +
                                               body + ") r = 1;\n    setcurpl(cp);\n    return r;\n}\n");
                    body = "(" + fn + "(" + (expr.empty() ? who : expr) + paramNames + ") != 0)";
                }
            }
        }
        std::string out = mark(c, body);
        curTitle = outer, curCall = outerCall;
        return out;
    }
    std::string conditionBody(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d || !d->condition) {
            issue(TriggerIssue::Level::Error, &c, -1, unknownBlock("condition", c));
            return "Never()";
        }
        blockChecks(c, *d);
        if (d->own) {
            const std::string call = ownCall(c, *d);
            return call.empty() ? "Never()" : "(" + call + " != 0)";
        }
        if (d->id == "cond.menuopen") {
            const int n = menuNumber(c, *d);
            menuBlocks = true;
            const std::string player = playerNumber(c, d->param("player"), raw(c, *d, "player"));
            return n ? "(sd_menuOpen[" + player + "] == " + std::to_string(n) + ")" : "Never()";
        }
        if (d->id == "cond.drawclick") {
            const int part = drawnPart(c, *d, "button", true);
            return part < 0 ? std::string("Never()") : "(sd_draw.sd_drawClicked(" + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + std::to_string(part + 1) + ") == 1)";
        }
        if (d->id == "cond.cardopen") {
            const int n = cardNumber(c, *d);
            cardBlocks = true;
            const std::string player = playerNumber(c, d->param("player"), raw(c, *d, "player"));
            return n ? "(sd_cardNow[" + player + "] == " + std::to_string(n) + ")" : "Never()";
        }
        if (d->id == "cond.timer") {
            const std::string place = timerPlace(c, *d), state = arg(c, *d, "state");
            if (place.empty()) return "Never()";
            if (whileDepth)
                issue(TriggerIssue::Level::Warning, &c, -1, "Timers do not go on while a loop runs. The loop can run up to its limit");
            else if (state == "ends" && inMapStart)
                issue(TriggerIssue::Level::Warning, &c, d->param("state"), "A timer does not end in On map start. Put this in a trigger in On every trigger cycle");
            return state == "ends" ? "(tmEnds[" + place + "] == 1)" : "(tmState[" + place + "] == " + (state == "running" ? "1" : state == "paused" ? "2" : "0") + ")";
        }
        // Game data read at its address: the unit types a player can make (228 bytes for each player), the stances
        // (12 bytes for each player; 0: enemy), shared vision (for each player, a bit for each player that gives it
        // vision) and the selections.
        if (d->id == "cond.unitallowed")
            return "(bread(0x57F27C + 228 * " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + " + " + tableIndex(value(c, *d, d->param("unit")), 228) + ") != 0)";
        if (d->id == "cond.allied")
            return "(bread(0x58D634 + 12 * " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + " + " + playerNumber(c, d->param("other"), raw(c, *d, "other")) + ") != 0)";
        if (d->id == "cond.sharesvision") {
            helpers.insert("vision");
            return "(sd_sharesVision(" + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + playerNumber(c, d->param("other"), raw(c, *d, "other")) + ") != 0)";
        }
        if (d->id == "cond.unitselected") {
            helpers.insert("selection");
            return "(sd_selected(" + unitAddr(unitRef(c, d->param("unit"), raw(c, *d, "unit"))) + ", " + player8(c, *d) + ") != 0)";
        }
        if (d->id == "cond.anyof" || d->id == "cond.not") {
            std::string inner = c.lists.empty() ? "" : conditions(c.lists[0], "||");
            if (inner.empty()) {
                issue(TriggerIssue::Level::Warning, &c, -1, d->title + " has no conditions");
                inner = "Never()";
            }
            return d->id == "cond.not" ? "!(" + inner + ")" : "(" + inner + ")";
        }
        if (d->code.rfind("@prop ", 0) == 0) return property(c, *d, true);
        if (d->id == "cond.unitalive" || d->id == "cond.unitdead") {
            const std::string v = raw(c, *d, "unit"), alive = "(" + unitLives(unitRef(c, d->param("unit"), v), v) + ")";
            return d->id == "cond.unitalive" ? alive : "!" + alive;
        }
        if (d->id == "cond.unitattacks") {
            helpers.insert("attacks");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v);
            if (localDepth)  // (sd_attacks keeps what it saw: one computer would then see other attacks than the others)
                issue(TriggerIssue::Level::Error, &c, -1, "Run local block: Unit attack started desyncs the game here. Check it outside the block");
            if (!turbo) issue(TriggerIssue::Level::Error, &c, -1, "Turn on EUD Turbo for Unit attack started");
            return "(" + unitLives(u, v) + " && sd_attacks(" + u + ") == 1)";
        }
        if (d->id == "cond.tilestate" || d->id == "cond.tilestatexy") {
            helpers.insert("tilestate");
            const bool build = raw(c, *d, "state") == "build";
            const std::string bits = build ? "sd_tilesBuild" : "sd_tilesWalk";
            if (globals.find("const " + bits + " =") == std::string::npos) {  // a bit for each tile of the map
                const std::vector<uint32_t> all = map.tileBits ? map.tileBits(build) : std::vector<uint32_t>{};
                globals += "const " + bits + " = EUDArray(list(";
                for (size_t i = 0; i < all.size(); ++i) globals += (i ? ", " : "") + std::to_string(all[i]);
                globals += all.empty() ? "0));\n" : "));\n";
            }
            if (d->id == "cond.tilestate") return "(sd_tileStateLoc(" + bits + ", " + arg(c, *d, "where") + ") == 1)";
            return "(sd_tileState(" + bits + ", " + arg(c, *d, "x") + ", " + arg(c, *d, "y") + ") == 1)";
        }
        if (d->id == "cond.unitkilledby") {  // dying, the same unit as kept (a variable), and its last attacker
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), gen = unitGen(v);
            const std::string same = gen.empty() ? "" : u + " != 0 && " + u + ".uniquenessIdentifier == " + gen + " && ";
            return "(" + same + u + ".order == 0 && " + u + ".lastAttackingPlayer == " + arg(c, *d, "player") + ")";
        }
        if (d->id == "cond.listitem") return "(" + listItem(c, *d) + " " + arg(c, *d, "cmp") + " " + arg(c, *d, "value") + ")";
        {  // the chat conditions: each computer compares its own player's line with the texts, MSQC sends which ones fit
            static const std::map<std::string, int> how = {{"cond.chat", 0}, {"cond.chatstarts", 1}, {"cond.chatends", 2}, {"cond.chatcontains", 3}, {"cond.chatany", 4}};
            if (const auto h = how.find(d->id); h != how.end()) {
                helpers.insert("chat");
                const std::string text = h->second == 4 ? std::string() : chatText(c, *d);
                const int k = chatTests.insert({{h->second, text}, int(chatTests.size()) + 1}).first->second;
                return "(msqc_Chat" + std::to_string(k) + "[" + player8(c, *d) + "] >= 1)";
            }
        }
        if (d->id == "cond.chatopen") return "(msqc_ChatOpenNow[" + player8(c, *d) + "] == " + (raw(c, *d, "state") == "closed" ? "0" : "1") + ")";
        if (d->id == "cond.herechat") return std::string("Memory(0x68C144, ") + (raw(c, *d, "state") == "closed" ? "Exactly, 0)" : "AtLeast, 1)");
        if (d->id == "cond.trains") return unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ".check_buildq(" + arg(c, *d, "type") + ")";
        if (d->id == "cond.upgrade")
            return "(bread(" + upgradeAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "upgrade")) + ") " + arg(c, *d, "cmp") + " " +
                   arg(c, *d, "n") + ")";
        if (d->id == "cond.unitcount")  // (the game's own tables of units, as val.unitcount and val.unitcountdone: for each type, a count for each player)
            return std::string("MemoryEPD(EPD(") + (raw(c, *d, "of") == "done" ? "0x584DE4" : "0x582324") + ") + 12 * " + tableIndex(value(c, *d, d->param("unit")), 228) + " + " +
                   playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + arg(c, *d, "cmp") + ", " + arg(c, *d, "n") + ")";
        if (d->id == "cond.tech") return "(bread(" + techAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "tech")) + ") != 0)";
        if (d->id == "cond.unitin") {
            helpers.insert("unitin");
            return "(sd_unitIn(" + arg(c, *d, "unit") + ", " + arg(c, *d, "where") + ") != 0)";
        }
        if (d->id == "cond.unitcasts" || d->id == "cond.unitcastsunit") {  // EUD Editor's CheckNoneTargetSkill and CheckTargetSkill
            helpers.insert("casts");
            return "(sd_castsOrder(" + arg(c, *d, "unit") + ", " + arg(c, *d, "order") + ", " + arg(c, *d, "range") + ", " + arg(c, *d, "unitloc") + ", " +
                   arg(c, *d, "pointloc") + ", " + (d->id == "cond.unitcastsunit" ? "1" : "0") + ") != 0)";
        }
        if (d->id == "cond.unitordertarget") helpers.insert("unitptr");
        return fill(c, *d, d->code);
    }

    // A list item (or one player's value of a player array): "v_list[index]", the index checked.
    std::string listItem(const TriggerCall& c, const TriggerDef& d) {
        const std::string list = arg(c, d, "list");
        const std::string name = raw(c, d, "list"), index = raw(c, d, "index");
        const int ii = d.param("index");
        const auto it = vars.find(name);
        const int listSize = it != vars.end() ? triggerListSize(it->second->variable, vars) : 8;
        if (ii >= 0 && ii < int(c.argBlocks.size()) && !c.argBlocks[size_t(ii)].empty())
            return list + "[" + checkIndex(value(c, d, ii), listSize) + "]";  // worked out in game
        const TriggerExprResult r = gx(index.empty() ? "0" : index);
        if (!r.ok) {
            issue(TriggerIssue::Level::Error, &c, ii, r.error);
            return list + "[0]";
        }
        if (it != vars.end() && r.constant) {
            const int size = triggerListSize(it->second->variable, vars);
            if (r.value < 0 || r.value >= size)
                issue(TriggerIssue::Level::Error, &c, ii,
                      it->second->variable.kind == TriggerVariable::Kind::PerPlayer ? "Use a player from 0 to 7 (Player 1 is 0)"
                                                                                     : "Use an item of " + name + " from 0 to " + std::to_string(size - 1));
        }
        return list + "[" + (r.constant ? r.code : checkIndex(r.code, listSize)) + "]";
    }

    // A structure's field. epScript reads SetDoodadState as its action, also after a point: that field is asked for by name.
    static std::string memberOf(const std::string& ref, const std::string& code) {
        const std::string action = ".SetDoodadState";
        if (code.size() <= action.size() || code.compare(code.size() - action.size(), action.size(), action) != 0) return ref + "." + code;
        return "py_getattr(" + ref + "." + code.substr(0, code.size() - action.size()) + ", \"" + action.substr(1) + "\")";
    }

    void noProperty(const TriggerCall& c, const TriggerDef& d) {
        const std::string v = raw(c, d, "prop");
        issue(TriggerIssue::Level::Error, &c, d.param("prop"),
              v.rfind(TriggerDef::kOwnParam, 0) == 0 ? "There is no parameter with the name " + v.substr(1) + " that says which property" : "Select a property");
    }

    // A property block: "<structure>.<member> = value" (actions) or "<structure>.<member> >= value" (conditions).
    // Debug build: the entry of a .dat table that the game works out.
    std::string structureEntry(const std::string& structure, const std::string& code) {
        static const std::map<std::string, int> sizes = {{"TrgUnit", 228}, {"Weapon", 130}, {"Flingy", 209}, {"Sprite", 517}, {"Image", 999},
                                                         {"Upgrade", 61},  {"Tech", 44},    {"UnitOrder", 189}, {"TrgPlayer", 12}};
        const auto it = sizes.find(structure);
        return it == sizes.end() ? code : tableIndex(code, it->second);
    }
    std::string property(const TriggerCall& c, const TriggerDef& d, bool condition) {
        const std::string structure = d.code.substr(6);
        const TriggerProperty* prop = triggerCallProperty(d, c.args);
        if (!prop) {
            noProperty(c, d);
            return condition ? "Never()" : "";
        }
        const std::string ref = structure == "CUnit" ? unitRef(c, d.param("unit"), raw(c, d, "unit")) : structure + "(" + structureEntry(structure, value(c, d, 0)) + ")";
        std::string v = value(c, d, d.param("value"));
        if (prop->scale > 1) {
            const bool literal = !v.empty() && std::all_of(v.begin(), v.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); });
            v = literal ? std::to_string(std::atoll(v.c_str()) * prop->scale) : "(" + v + ") * " + std::to_string(prop->scale);
        }
        const std::string member = memberOf(ref, prop->code);
        const bool number = prop->type == "Number" || prop->type.rfind("Unclear:", 0) == 0;
        if (condition) {
            const std::string cmp = raw(c, d, "cmp");
            if (copiedProperty.count(&c) || (prop->type == "YesNo" && isFlag(raw(c, d, "value")))) return "(" + member + " " + value(c, d, d.param("cmp")) + " " + v + ")";
            if (prop->type == "YesNo") {
                if (cmp != "==" && cmp != "!=") issue(TriggerIssue::Level::Error, &c, d.param("cmp"), "This is yes or no. Use exactly or not");
                const bool wantSet = (raw(c, d, "value") != "0") == (cmp != "!=");
                return wantSet ? "(" + member + ")" : "!(" + member + ")";
            }
            if (!number && cmp != "==" && cmp != "!=") issue(TriggerIssue::Level::Warning, &c, d.param("cmp"), "Compares " + prop->label + " as a number");
            return "(" + member + " " + value(c, d, d.param("cmp")) + " " + v + ")";
        }
        // Only the number would change, not the units: the game then stops when the Carrier or Reaver dies (TRG-255).
        if (structure == "CUnit" && !triggerPropertyWritable(*prop)) {
            issue(TriggerIssue::Level::Warning, &c, d.param("prop"),
                  "Setting the units in or out of a hangar crashes the game when the Carrier or Reaver dies. The built map skips this block. Use Add to hangars instead");
            return "";
        }
        const std::string mod = raw(c, d, "mod");
        // A building with more hit points than its maximum stops the game at the next hit: a warning for a unit on the map.
        if (const std::string u = raw(c, d, "unit"); structure == "CUnit" && prop->code == "hp" && mod == "SetTo" && u.size() > 1 && u[0] == '@' && isNumber(raw(c, d, "value"))) {
            const uint32_t serial = uint32_t(std::strtoul(u.c_str() + 1, nullptr, 10));
            for (const auto& mu : map.units)
                if (mu.serial == serial && size_t(mu.type) < map.buildingHp.size() && map.buildingHp[size_t(mu.type)] &&
                    std::strtoul(raw(c, d, "value").c_str(), nullptr, 10) > map.buildingHp[size_t(mu.type)])
                    issue(TriggerIssue::Level::Warning, &c, d.param("value"),
                          "The building has at most " + std::to_string(map.buildingHp[size_t(mu.type)]) + " hit points. With more, the game can stop when it is hit");
        }
        if (!number && mod != "SetTo") issue(TriggerIssue::Level::Error, &c, d.param("mod"), prop->label + " is not a number. Use set to");
        if (member.rfind("py_getattr(", 0) == 0) return "py_setattr(" + member.substr(11, member.size() - 12) + ", " + v + ");";
        return member + (mod == "Add" ? " += " : mod == "Subtract" ? " -= " : " = ") + v + ";";
    }

    std::string actions(const std::vector<TriggerCall>& list) {
        std::string out;
        std::vector<std::string> mine;  // the list's own variables: gone after it
        const std::string outerList = paramList, outerNames = paramNames;
        for (const auto& c : list)
            if (c.enabled) {
                out += action(c);
                if (c.def == "act.newvar") addLocal(c, mine);
            }
        for (const std::string& name : mine) vars.erase(name);
        paramList = outerList, paramNames = outerNames;
        return out;
    }
    std::string body(const TriggerCall& c, size_t list) { return list < c.lists.size() ? indentLines(actions(c.lists[list]), "    ") : ""; }

    // An action; one shown to one player (to: Player 1-8) is done as that player's: the current player set to
    // them for it, and back.
    int toPlayerBlocks = 0;
    std::string action(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const std::string outer = curTitle;
        const TriggerCall* const outerCall = std::exchange(curCall, &c);
        curTitle = d ? d->title : c.def;
        std::string out = mark(c, actionShown(c));
        curTitle = outer, curCall = outerCall;
        return out;
    }
    std::string actionShown(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const bool shows = d && d->has("local");  // only shows or plays something: a local value is safe in it
        localDepth += shows;
        std::string out = actionBody(c);
        localDepth -= shows;
        if (d && !d->condition && d->param("who") >= 0 && !out.empty()) {  // for other players: as each of them, the current player
            if (const std::string expr = whoExpr(c, *d); !expr.empty() && expr != "CurrentPlayer" && expr != "getcurpl()") {  // one player from a value (the current player: as it is, TRG-71)
                const std::string n = std::to_string(++endLoops);
                out = "{\n    const cpWho" + n + " = getcurpl();\n    setcurpl(" + expr + ");\n" + indentLines(out, "    ") + "    setcurpl(cpWho" + n + ");\n}\n";
            } else if (const unsigned mask = whoMask(c, *d)) {
                const std::string n = std::to_string(++endLoops);
                char m[16];
                std::snprintf(m, sizeof m, "0x%02X", mask);
                out = "{\n    const cpWho" + n + " = getcurpl();\n    for (var plWho" + n + " = 0; plWho" + n + " < 8; plWho" + n + "++) {\n        if (((" + m +
                      " >> plWho" + n + ") & 1) != 0 && playerexist(plWho" + n + ")) {\n            setcurpl(plWho" + n + ");\n" + indentLines(out, "            ") +
                      "        }\n    }\n    setcurpl(cpWho" + n + ");\n}\n";
            }
        }
        if (!d || d->condition || d->param("to") < 0 || out.empty()) return out;
        const int ti = d->param("to");
        // Only "who sees it" sets the current player. Another "to" (Give units' player, a location, a number) is the
        // action's own argument: setting the current player to it would change "the current player" in the action.
        if (d->params[size_t(ti)].type != "DisplayTo") return out;
        const std::string to = raw(c, *d, "to");
        std::string player;
        if (to.size() >= 2 && to[0] == 'P' && std::isdigit(static_cast<unsigned char>(to[1]))) {
            const int pl = std::atoi(to.c_str() + 1) - 1;
            if (pl < 0 || pl > 7) return out;
            player = std::to_string(pl);
        } else if ((ti < int(c.argBlocks.size()) && !c.argBlocks[size_t(ti)].empty()) || (to != "all" && to != "current" && !to.empty())) {
            localDepth += shows;
            player = value(c, *d, ti);  // one player from a variable or a value (Player 1 is 0)
            localDepth -= shows;
        } else {
            return out;
        }
        // To the current player: it is already the current player. setcurpl(CurrentPlayer) would write 13 (no player).
        if (player == "CurrentPlayer" || player == "getcurpl()") return out;
        const std::string v = "cpTo" + std::to_string(++toPlayerBlocks);
        if (d->id == "act.circlecolor")  // the owner "the current player" is the one before
            for (size_t at = 0; (at = out.find("getcurpl()", at)) != std::string::npos; at += v.size()) out.replace(at, 10, v);
        return "{\n    const " + v + " = getcurpl();\n    setcurpl(" + player + ");\n" + indentLines(out, "    ") + "    setcurpl(" + v + ");\n}\n";
    }
    // A text with values, as eudplib's format text and its values (", a, b"). `before`: the lines that it needs first.
    // `text`: the text in place of the block's own.
    void formatText(const TriggerCall& c, const TriggerDef& d, std::string& fmt, std::string& values, std::string& before, const std::string* text = nullptr) {
        const auto* gameValues = c.textValues();
        for (const auto& p : triggerTextParts(text ? *text : raw(c, d, "text"))) {
            if (p.kind == TriggerTextPart::Kind::Words) {
                for (char ch : p.text) fmt += ch == '{' ? "{{" : ch == '}' ? "}}" : std::string(1, ch);
                continue;
            }
            // A text variable shows its text: {:t} with its place (the format typed with it does not matter).
            const auto tv = p.kind == TriggerTextPart::Kind::Expression ? vars.find(p.text) : vars.end();
            const bool textVar = tv != vars.end() && tv->second->variable.kind == TriggerVariable::Kind::Text;
            differed |= textVar;
            if (p.format == "m") {  // a timer's time left as minutes and seconds: three numbers
                const TriggerExprResult r = gx(p.text);
                if (p.kind != TriggerTextPart::Kind::Expression || (r.ok && !triggerTimerAlone(p.text, vars)))
                    issue(TriggerIssue::Level::Error, &c, d.param("text"), "Minutes and seconds works only with a timer");
                else if (!r.ok) issue(TriggerIssue::Level::Error, &c, d.param("text"), "{" + p.text + "}: " + r.error);
                else {
                    const std::string kept = "tc" + std::to_string(++timerValues);
                    before += "const " + kept + " = sd_timerClock" + r.code.substr(std::string("sd_timerLeft").size()) + ";\n";
                    fmt += "{}:{}{}", values += ", " + kept + "[0], " + kept + "[1], " + kept + "[2]";
                }
                continue;
            }
            fmt += textVar ? "{:t}" : p.format.empty() ? "{}" : "{:" + p.format + "}";
            if (p.kind == TriggerTextPart::Kind::Expression) {
                const TriggerExprResult r = gx(p.text);
                if (!r.ok) issue(TriggerIssue::Level::Error, &c, d.param("text"), "{" + p.text + "}: " + r.error);
                values += ", " + (r.ok ? r.code : std::string("0"));
            } else if (gameValues && p.value >= 0 && p.value < int(gameValues->size())) {
                values += ", " + valueBlock((*gameValues)[size_t(p.value)]);
            } else {
                issue(TriggerIssue::Level::Error, &c, d.param("text"), "A value in the text is missing. Insert it again.");
                values += ", 0";
            }
        }
    }
    // A text menu's number in the code (from 1, in the tree's order); 0 when the block has none (an error).
    std::map<const TriggerNode*, int> menuNumbers;
    int menuNumber(const TriggerCall& c, const TriggerDef& d) {
        const std::string name = raw(c, d, "menu");
        if (name.empty()) return issue(TriggerIssue::Level::Error, &c, d.param("menu"), "Select a text menu"), 0;
        target(c, d.param("menu"), "MenuTarget", name);  // (its check)
        const auto it = vars.find(name);
        const auto n = it == vars.end() ? menuNumbers.end() : menuNumbers.find(it->second);
        return n == menuNumbers.end() ? 0 : n->second;
    }
    std::map<const TriggerNode*, int> cardNumbers;  // the same for the command cards
    int cardNumber(const TriggerCall& c, const TriggerDef& d) {
        const std::string name = raw(c, d, "card");
        if (name.empty()) return issue(TriggerIssue::Level::Error, &c, d.param("card"), "Select a command card"), 0;
        target(c, d.param("card"), "CardTarget", name);  // (its check)
        const auto it = vars.find(name);
        const auto n = it == vars.end() ? cardNumbers.end() : cardNumbers.find(it->second);
        return n == cardNumbers.end() ? 0 : n->second;
    }
    // The room that a text with values takes: eudplib writes each part in whole groups of 4 bytes; a text variable has 4 for each of its letters.
    int textRoom(const std::string& text) const {
        int room = 16;
        for (const auto& p : triggerTextParts(text)) {
            const auto tv = p.kind == TriggerTextPart::Kind::Expression ? vars.find(p.text) : vars.end();
            room += p.kind == TriggerTextPart::Kind::Words ? 2 * int(p.text.size()) + 8
                    : tv != vars.end() && tv->second->variable.kind == TriggerVariable::Kind::Text ? 4 * std::clamp(tv->second->variable.size, 1, TriggerVariable::kTextRoomMax) + 8
                    : p.format == "s" || p.format == "t" ? 1024 : 64;
        }
        return room;
    }
    std::string actionBody(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d || d->condition || d->value) {
            issue(TriggerIssue::Level::Error, &c, -1, unknownBlock("action", c));
            return "";
        }
        blockChecks(c, *d);
        const std::string tag = "  // " + d->title;
        if (d->own) {
            const std::string call = ownCall(c, *d);
            return call.empty() ? call : call + ";" + tag + "\n";
        }
        const std::string& id = d->id;
        loopChecks(c, *d);
        if (id == "act.donothing") return "";
        if (id == "act.timerdo") {
            const std::string place = timerPlace(c, *d), what = arg(c, *d, "do");
            if (what != "start") return place.empty() ? "" : (what == "stop" ? "sd_timerStop(" : what == "pause" ? "sd_timerPause(" : "sd_timerResume(") + place + ");" + tag + "\n";
            const int len = d->param("len");
            const bool own = raw(c, *d, "len").empty() && !(len < int(c.argBlocks.size()) && !c.argBlocks[size_t(len)].empty());
            std::string before, time;
            if (!own) time = timerTime(c, *d, "len", false, before);
            if (place.empty()) return "";
            if (own) {  // (a length that is wrong: the timer has the error)
                const TriggerVariable& v = vars.find(raw(c, *d, "timer"))->second->variable;
                int64_t ms = 0;
                triggerTimerMs(v.initial, v.timerFrames, vars, ms);
                const TimerSpan t = timerSpanFromNow(ms);
                time = std::to_string(t.frames) + ", " + std::to_string(t.rest);
            }
            return before + "sd_timerStart(" + place + ", " + time + ");" + tag + "\n";
        }
        if (id == "act.timertime") {
            const std::string place = timerPlace(c, *d), mod = arg(c, *d, "mod");
            std::string before;
            const std::string time = timerTime(c, *d, "n", mod != "SetTo", before);
            if (place.empty()) return "";
            return before + (mod == "Add" ? "sd_timerAdd(" : mod == "Subtract" ? "sd_timerSubtract(" : "sd_timerSet(") + place + ", " + time + ");" + tag + "\n";
        }
        if (id == "act.unitorder" || id == "act.unitorderat" || id == "act.unitorderxy" || id == "act.unitorderunit") {  // one unit's order, as a command gives it
            helpers.insert("order");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), order = raw(c, *d, "order"), o = datCode("orders", std::atoi(order.c_str()));
            // An order brings a unit that dies back with no hit points, and an order on a unit that is gone crashes the game.
            const std::string lives = "if (" + unitLives(u, v) + ") ";
            if (id == "act.unitorder" && (order == "109" || order == "110")) {  // Cloak, Decloak: orders that the unit does beside its order
                helpers.insert("cloak");
                return lives + "sd_cloak(" + u + ", " + (order == "109" ? "1" : "0") + ");" + tag + "\n";
            }
            if (id == "act.unitorderat") return lives + "sd_orderAt(" + u + ", " + o + ", " + locAddr(arg(c, *d, "where")) + ");" + tag + "\n";
            if (id == "act.unitorderxy") return lives + "sd_order(" + u + ", " + o + ", " + arg(c, *d, "x") + ", " + arg(c, *d, "y") + ", 0);" + tag + "\n";
            if (id == "act.unitorderunit") {
                const std::string tv = raw(c, *d, "target"), t = unitRef(c, d->param("target"), tv);
                return "if (" + unitLives(u, v) + (tv == v ? "" : " && " + unitLives(t, tv)) + ") sd_order(" + u + ", " + o + ", " + t + ".posX, " + t + ".posY, " + unitAddr(t) + ");" + tag + "\n";
            }
            return lives + "sd_order(" + u + ", " + o + ", " + u + ".posX, " + u + ".posY, 0);" + tag + "\n";
        }
        if (id == "act.unitbuild" || id == "act.unitmorph" || id == "act.unittrain" || id == "act.unithotkey") {  // EUD Editor's TETools
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), lives = "if (" + unitLives(u, v) + ") ";
            if (map.known && v.size() > 1 && v[0] == '@' && (id == "act.unitbuild" || id == "act.unitmorph")) {  // a unit on the map: its type is known
                const uint32_t serial = uint32_t(std::strtoul(v.c_str() + 1, nullptr, 10));
                const auto it = std::find_if(map.units.begin(), map.units.end(), [&](const auto& mu) { return mu.serial == serial; });
                const bool build = id == "act.unitbuild";
                if (it != map.units.end() && (build ? it->type != 7 && it->type != 41 && it->type != 64 : it->type != 35 && it->type != 36 && it->type != 59))
                    issue(TriggerIssue::Level::Warning, &c, d->param("unit"),
                          build ? "Only a Terran SCV, a Zerg Drone or a Protoss Probe builds with this block. For other units, it does nothing"
                                : "Only a Zerg Larva, a Zerg Egg or a Zerg Cocoon morphs with this block. For other units, it does nothing");
            }
            if (id == "act.unitbuild") {
                helpers.insert("unitbuild");
                return lives + "sd_unitBuild(" + u + ", " + arg(c, *d, "building") + ", " + arg(c, *d, "where") + ");" + tag + "\n";
            }
            if (id == "act.unithotkey") {
                helpers.insert("unithotkey");
                return lives + "sd_unitHotkey(" + u + ", " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + arg(c, *d, "group") + ", " +
                       arg(c, *d, "slot") + ");" + tag + "\n";
            }
            helpers.insert(id == "act.unitmorph" ? "unitmorph" : "unittrain");
            return lives + (id == "act.unitmorph" ? "sd_unitMorph(" : "sd_unitTrain(") + u + ", " + arg(c, *d, "type") + ");" + tag + "\n";
        }
        if (id == "act.rotateloc") {
            helpers.insert("rotateloc");
            return "sd_rotateLoc(" + arg(c, *d, "where") + ", " + arg(c, *d, "center") + ", " + arg(c, *d, "a") + ");" + tag + "\n";
        }
        if (id == "act.attackfx") {
            helpers.insert("attackfx");
            return "sd_attackFx(" + arg(c, *d, "attacker") + ", " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + arg(c, *d, "src") + ", " +
                   arg(c, *d, "target") + ", " + arg(c, *d, "dst") + ");" + tag + "\n";
        }
        if (id == "act.unitgive") {  // the game's Give units on this one unit (counts, supply and color follow)
            helpers.insert("giveunit");
            return "sd_giveUnit(" + unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ", " + arg(c, *d, "player") + ", " + (raw(c, *d, "orders") == "1" ? "1" : "0") + ");" + tag + "\n";
        }
        if (id == "act.unitmove") {
            helpers.insert("unitmove"), helpers.insert("place");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v);
            return "if (" + unitLives(u, v) + ") sd_unitMove(" + u + ", " + arg(c, *d, "where") + ", " + (raw(c, *d, "orders") == "1" ? "1" : "0") + ");" + tag + "\n";
        }
        if (id == "act.unitspeed") {
            helpers.insert("unitspeed");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v);
            return "if (" + unitLives(u, v) + ") sd_unitSpeed(" + u + ", " + arg(c, *d, "pct") + ");" + tag + "\n";
        }
        if (id == "act.unitblock") {
            helpers.insert("unitblock");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), state = raw(c, *d, "state");
            if (!turbo && state != "0") issue(TriggerIssue::Level::Warning, &c, -1, "The unit can still attack at times. Turn on EUD Turbo");
            return "if (" + unitLives(u, v) + ") sd_unitBlock(" + u + ", " + (state == "0" ? "0" : "1") + ");" + tag + "\n";
        }
        if (id == "act.unitpush") {
            helpers.insert("unitpush");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v);
            if (!turbo) issue(TriggerIssue::Level::Error, &c, -1, "Turn on EUD Turbo for Push this unit");
            return "if (" + unitLives(u, v) + ") sd_unitPush(" + u + ", " + arg(c, *d, "d") + ", " + arg(c, *d, "a") + ", " + arg(c, *d, "v") + ");" + tag + "\n";
        }
        if (id == "act.unitcolor") {  // (set_color leaves out the turret of a tank or a Goliath)
            helpers.insert("unitcolor");
            return "sd_unitColor(" + unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ", " + arg(c, *d, "player") + ");" + tag + "\n";
        }
        if (id == "act.unitpaint") {
            helpers.insert("unitpaint");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), color = raw(c, *d, "color");
            if (unitPaints.insert(color).second && unitPaints.size() > 3)
                issue(TriggerIssue::Level::Warning, &c, d->param("color"), "A map can use 3 colors with Custom unit color. Select a color that it uses already");
            return "if (" + unitLives(u, v) + ") sd_unitPaint(" + u + ", " + color + ");" + tag + "\n";
        }
        if (id == "act.allianceown") {
            helpers.insert("allianceown");
            return "sd_allianceOwn(" + player8(c, *d) + ", " + (raw(c, *d, "status") == "Ally" ? "0" : "1") + ");" + tag + "\n";
        }
        if (id == "act.aitarget") {
            helpers.insert("aitarget");
            const std::string how = raw(c, *d, "priority");
            return "sd_aiTarget(" + arg(c, *d, "unit") + ", " + (how == "normal" ? "0" : how == "last" ? "1" : "30000") + ");" + tag + "\n";
        }
        if (id == "act.victoryone") {
            helpers.insert("victoryone");
            return "sd_victoryOne(" + player8(c, *d) + ");" + tag + "\n";
        }
        if (id == "act.unitsurvive") {  // (a unit that dies has the order 0, so unitLives does not fit)
            helpers.insert("survive");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), gen = unitGen(v);
            const std::string same = gen.empty() ? "" : u + " != 0 && " + u + ".uniquenessIdentifier == " + gen + " && ";
            if (!turbo) issue(TriggerIssue::Level::Error, &c, -1, "Turn on EUD Turbo for Survive deadly hit");
            if (unlimiter && v == "the unit" && !unitLoopOnePlayer.empty() && !unitLoopOnePlayer.back())  // (that loop passes over a unit with the order Die)
                issue(TriggerIssue::Level::Error, &c, d->param("unit"), "For each unit misses deadly hits with More units and sprites. Select one player in For each unit");
            return "if (" + same + "sd_survive(" + u + ", " + arg(c, *d, "n") + ") == 1) {" + tag + "\n" + body(c, 0) + "}\n";
        }
        if (id == "act.unitpass") {
            helpers.insert("pass");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), state = raw(c, *d, "state");
            if (!turbo && state != "0") issue(TriggerIssue::Level::Warning, &c, -1, "Flying units still push each other apart. Turn on EUD Turbo");
            return "if (" + unitLives(u, v) + ") sd_pass(" + u + ", " + (state == "0" ? "0" : "1") + ");" + tag + "\n";
        }
        if (id == "act.unitplace") {
            helpers.insert("place");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v);
            if (!turbo) issue(TriggerIssue::Level::Warning, &c, -1, "The unit takes no orders for 2 seconds. Turn on EUD Turbo");
            return "if (" + unitLives(u, v) + ") sd_place(" + u + ", " + arg(c, *d, "x") + ", " + arg(c, *d, "y") + ");" + tag + "\n";
        }
        if (id == "act.unitbeside") {
            helpers.insert("beside"), helpers.insert("place");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), tv = raw(c, *d, "target"), t = unitRef(c, d->param("target"), tv);
            if (v == tv) issue(TriggerIssue::Level::Warning, &c, d->param("target"), "A unit cannot stay beside itself. Select another unit");
            if (!turbo) issue(TriggerIssue::Level::Warning, &c, -1, "The unit moves only every 2 seconds. Turn on EUD Turbo");
            return "if (" + unitLives(u, v) + " && " + unitLives(t, tv) + ") sd_beside(" + u + ", " + t + ", " + arg(c, *d, "d") + ", " + arg(c, *d, "a") + ", " +
                   (raw(c, *d, "turn") == "1" ? "1" : "0") + ");" + tag + "\n";
        }
        if (id == "act.locbeside") {
            helpers.insert("locbeside");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v);
            return "if (" + unitLives(u, v) + ") sd_locBeside(" + arg(c, *d, "where") + ", " + u + ", " + arg(c, *d, "d") + ", " + arg(c, *d, "a") + ", " +
                   (raw(c, *d, "turn") == "1" ? "1" : "0") + ");" + tag + "\n";
        }
        if (id == "act.unitvital") {  // up to the unit's most; down to 0 (no hit points: the unit dies)
            helpers.insert("vital"), helpers.insert("upgrade");
            return "sd_vital(" + unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ", " + raw(c, *d, "vital") + ", " + raw(c, *d, "mod") + ", " +
                   arg(c, *d, "n") + ");" + tag + "\n";
        }
        if (id == "act.comment") return "// " + raw(c, *d, "text") + "\n";
        if (id == "act.unitallow")
            return "bwrite(0x57F27C + 228 * " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + " + " + tableIndex(value(c, *d, d->param("unit")), 228) + ", " +
                   (raw(c, *d, "state") == "0" ? "0" : "1") + ");" + tag + "\n";
        if (id == "act.sharevision") {
            helpers.insert("vision");
            const std::string state = raw(c, *d, "state");
            return "sd_shareVision(" + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + playerNumber(c, d->param("other"), raw(c, *d, "other")) + ", " +
                   (state == "Disable" ? "0" : state == "Toggle" ? "2" : "1") + ");" + tag + "\n";
        }
        if (id == "act.brightness") {  // the screen's brightness is this computer's (local data)
            const std::string set = "dwwrite(0x657A9C, " + arg(c, *d, "n") + ");";
            return toAll(c, *d) ? set + tag + "\n" : "if (IsUserCP()) { " + set + " }" + tag + "\n";
        }
        if (id == "act.playercolor") {
            helpers.insert("playercolor");
            return "sd_playerColor(" + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + raw(c, *d, "color") + ");" + tag + "\n";
        }
        if (id == "act.circlecolor") {  // this computer's own table: a byte for each owner (local data)
            const std::string set = "bwrite(0x581D6A + " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + raw(c, *d, "color") + ");";
            return toAll(c, *d) ? set + tag + "\n" : "if (IsUserCP()) { " + set + " }" + tag + "\n";
        }
        if (id == "act.stars") {  // the map's tileset (the EUD Book: Tileset, 2 bytes): the game draws the stars on Space Platform, 1
            const std::string on = "SetMemoryX(0x57F1DC, SetTo, 1, 0xFFFF);", off = "SetMemoryX(0x57F1DC, SetTo, 0, 0xFFFF);", m = raw(c, *d, "mode");
            if (m == "Toggle") return "if (MemoryX(0x57F1DC, Exactly, 1, 0xFFFF)) { " + off + " } else { " + on + " }" + tag + "\n";
            return (m == "Disable" ? off : on) + tag + "\n";
        }
        if (id == "act.damagemult") {
            helpers.insert("damagemult");
            return "sd_setDamagePct(" + raw(c, *d, "dtype") + ", " + raw(c, *d, "size") + ", " + arg(c, *d, "pct") + ");" + tag + "\n";
        }
        if (id == "act.foreachselected") {  // the player's selection: up to 12 unit pointers, the first 0 ends it
            const std::string p = player8Value(c, *d);  // (a player from a value that is not Player 1 to 8: no units; the value is read one time)
            ++unitLoops, ++loops;
            const std::string n = std::to_string(unitLoops), each = body(c, 0);
            --unitLoops, --loops;
            const std::string i = "si" + n, cu = "cu" + n;
            return "{" + tag + "\n    const pl" + n + " = " + p + ";\n    const sel" + n + " = 0x6284E8 + 48 * pl" + n + ";\n    var " + i + " = 0;\n    if (pl" + n + " > 7) " + i + " = 12;\n    while (" + i + " < 12) {\n        const sp" + n + " = dwread(sel" + n +
                   " + 4 * " + i + ");\n        if (sp" + n + " == 0) break;\n        const " + cu + " = CUnit.from_ptr(sp" + n + ");\n" + indentLines(each, "    ") + "        " + i +
                   " += 1;\n    }\n}\n";
        }
        // An empty text for the chat lines: character 13, an empty line. With "" the game or eudplib shows nothing for
        // the current player and another text of the map for all players.
        auto shown = [](const std::string& quoted) { return quoted == "\"\"" ? std::string("\"\\x0D\"") : quoted; };
        if (id == "act.createunit" || id == "act.createunitprops" || id == "act.createunitvar") {
            // The game's Create units makes only a unit type that has "Unit Listing & Palette" in its Staredit
            // Availability Flags (the units.dat in use); for the other types it does nothing and shows no message.
            if (const std::string u = raw(c, *d, "unit"); isNumber(u))
                if (const size_t n = size_t(std::strtoul(u.c_str(), nullptr, 10)); n < map.unitNotMade.size() && map.unitNotMade[n])
                    issue(TriggerIssue::Level::Warning, &c, d->param("unit"), "The game does not create this unit type with a trigger: the block makes no unit");
        }
        const bool all = toAll(c, *d);
        if (id == "act.display") return std::string(all ? "DisplayTextAll(" : "DisplayText(") + shown(arg(c, *d, "text")) + ");" + tag + "\n";
        if (id == "act.objectives") return std::string(all ? "SetMissionObjectivesAll(" : "SetMissionObjectives(") + (raw(c, *d, "text").empty() ? std::string("0") : arg(c, *d, "text")) + ");" + tag + "\n";
        if (id == "act.playsound") return std::string(all ? "PlayWAVAll(" : "PlayWAV(") + arg(c, *d, "sound") + ");" + tag + "\n";
        // For all players: sd_centerViewAll, not eudplib's CenterViewAll. The game can hold a trigger at CenterView (it
        // scrolls the view in a single-player game), and then the actions after it in that trigger do not run: with
        // CenterViewAll that is the action that gives the current player back, and the blocks after it went wrong.
        if (all && (id == "act.centerview" || id == "act.camerafollow" || id == "act.cameranearest" || id == "act.camerapan" || id == "act.camerashake")) helpers.insert("centerall");
        if (id == "act.centerview") return std::string(all ? "sd_centerViewAll(" : "CenterView(") + arg(c, *d, "where") + ");" + tag + "\n";
        if (id == "act.camerafollow" && cameraPart(c, *d)) {  // (gliding: the helper has the camera's place of each player)
            helpers.insert("camerasmooth");
            return "sd_camUnit(" + unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ", " + (all ? "8" : "getcurpl()") + ", " + std::to_string(cameraPart(c, *d)) + ", " +
                   arg(c, *d, "where") + ");" + tag + "\n" + (all ? "sd_centerViewAll(" : "CenterView(") + arg(c, *d, "where") + ");\n";
        }
        if (id == "act.camerafollow")  // the location to the unit, then the view to the location (CenterView knows the screen's size)
            return unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ".setloc(" + arg(c, *d, "where") + ");" + tag + "\n" +
                   (all ? "sd_centerViewAll(" : "CenterView(") + arg(c, *d, "where") + ");\n";
        if (id == "act.camerapan" || id == "act.camerashake") {  // one step on each trigger cycle, from when the trigger first reaches it
            // tm: the start (game tick + 1; 0: not started); tmend: the tick + 1 of the last step (inside For each player,
            // each player gets that step); tmk: the steps so far (the shake's phase, also when triggers do not run on
            // each frame).
            if (atMapStart || sequenceDepth)
                issue(TriggerIssue::Level::Warning, &c, -1,
                      d->title + " moves one step each time its trigger runs: in On map start, with Run once or in a Sequence it runs once. Put it in a trigger in On every trigger cycle without Run once");
            helpers.insert("camera");
            const std::string tm = "tm" + std::to_string(++timers), frames = "(" + arg(c, *d, "s") + ") * 1000 / 42", where = arg(c, *d, "where");
            globals += "var " + tm + " = 0;\nvar " + tm + "end = 0;\nvar " + tm + "k = 0;\n";
            std::string step = "    var " + tm + "t = getgametick() + 1 - " + tm + ";\n    " + tm + "k += 1;\n    if (" + tm + "t >= " + frames + ") {\n        " + tm + "t = " +
                               frames + ";\n        " + tm + "end = getgametick() + 1;\n    }\n";
            if (id == "act.camerapan")
                step += "    sd_camPan(" + arg(c, *d, "from") + ", " + arg(c, *d, "dest") + ", " + where + ", " + tm + "t, " + frames + ");\n";
            else
                step += "    if (" + tm + "end != 0) sd_camShake(" + arg(c, *d, "center") + ", " + where + ", 0, 0);\n    else sd_camShake(" + arg(c, *d, "center") + ", " +
                        where + ", " + arg(c, *d, "px") + ", " + tm + "k);\n";
            return "if (" + tm + "end == 0 || " + tm + "end == getgametick() + 1) {" + tag + "\n    if (" + tm + " == 0) " + tm + " = getgametick() + 1;\n" + step + "    " +
                   (all ? "sd_centerViewAll(" : "CenterView(") + where + ");\n}\n";
        }
        if (id == "act.musicplay") {  // R51: the sound again each time its length passed, on each computer (as euddraft's bgmplayer)
            const int n = ++musics;
            if (!music) {
                music = true;
                globals += "var sd_bgm = 0;\nvar sd_bgmNext = 0;\nvar sd_bgmFor = 0;\nvar sd_bgmLen = 0;\n";
            }
            // The music's player (afterTriggerExec): the real time of this computer (ms; 0x51CE8C counts down), and the
            // sound for this computer's player only (a sound is this computer's own: no desync). The length is read when
            // the action runs (its value can be the trigger's own); the players are bits, so that For each player plays it
            // for each of them.
            perCycle += "    if (sd_bgm == " + std::to_string(n) + " && sd_bgmNext <= 0xFFFFFFFF - dwread(0x51CE8C)) {\n"
                        "        sd_bgmNext = 0xFFFFFFFF - dwread(0x51CE8C) + sd_bgmLen * 1000;\n"
                        "        if (sd_bgmFor & (1 << getuserplayerid())) {\n            const sd_bgmCp = getcurpl();\n"
                        "            setcurpl(getuserplayerid());\n            PlayWAV(" + arg(c, *d, "sound") + ");\n            setcurpl(sd_bgmCp);\n        }\n    }\n";
            return "if (sd_bgm != " + std::to_string(n) + ") {" + tag + "\n    sd_bgm = " + std::to_string(n) + ";\n    sd_bgmFor = 0;\n}\nsd_bgmNext = 0;\nsd_bgmLen = " +
                   arg(c, *d, "s") + ";\nsd_bgmFor = sd_bgmFor | " + (all ? "0xFF" : "(1 << getcurpl())") + ";\n";
        }
        if (id == "act.musicstop") {
            if (!music) {
                music = true;
                globals += "var sd_bgm = 0;\nvar sd_bgmNext = 0;\nvar sd_bgmFor = 0;\nvar sd_bgmLen = 0;\n";
            }
            return "sd_bgm = 0;" + tag + "\n";
        }
        // The project's music tracks (media.h: generated/sdmusic.eps): the players' values change on every computer; each
        // computer plays only its own player's track, so the blocks are local (they change only what a player hears).
        if (id == "act.trackplay" || id == "act.trackstop" || id == "act.trackpause" || id == "act.trackresume") {
            musicTracks = true;
            if (map.musicTracks.empty() && id != "act.trackplay")  // (Build makes the player only for a project with tracks)
                issue(TriggerIssue::Level::Error, &c, -1, "The project has no music tracks. Add one in the Assets workspace, or remove this block");
            const std::string mask = all ? "0xFF" : "(1 << getcurpl())";
            if (id == "act.trackplay") {
                const std::string n = arg(c, *d, "track");
                return "sd_music.sd_musicPlay(" + n + ", " + ee3SoundIndex(std::atoi(n.c_str()), true) + ", " + mask + ");" + tag + "\n";
            }
            if (id == "act.trackstop") return "sd_music.sd_musicStop(" + mask + ");" + tag + "\n";
            return "sd_music.sd_musicPause(" + mask + ", " + (id == "act.trackresume" ? "1" : "0") + ");" + tag + "\n";
        }
        if (id == "act.dotdraw") {  // the dots are units: every computer makes them (media.h: generated/sddots.eps)
            dotImages = true;
            return "sd_dots.sd_dotDraw(" + arg(c, *d, "image") + ", " + arg(c, *d, "unit") + ", " + arg(c, *d, "player") + ", " + arg(c, *d, "where") +
                   ", " + arg(c, *d, "px") + ");" + tag + "\n";
        }
        if (id == "act.pictureshow" || id == "act.picturehide") {  // sprites of the game: every computer has them (effect_picture.h)
            if (id == "act.picturehide") return "sd_pictures.sd_pictureHide(" + arg(c, *d, "picture") + ");" + tag + "\n";
            return "sd_pictures.sd_pictureShow(" + arg(c, *d, "picture") + ", " + arg(c, *d, "where") + ", " + arg(c, *d, "play") + ");" + tag + "\n";
        }
        if (id == "act.drawshow" || id == "act.drawshowat" || id == "act.drawshowhere" || id == "act.drawhide" || id == "act.drawstay" || id == "act.drawstayhere") {  // (drawing.h)
            const std::string name = raw(c, *d, "drawing");
            if (name.empty()) return issue(TriggerIssue::Level::Error, &c, d->param("drawing"), "Select an element"), "";
            const auto v = vars.find(name);
            const int at = v == vars.end() ? -1 : drawings.drawingOf(v->second);
            if (at < 0) return issue(TriggerIssue::Level::Error, &c, d->param("drawing"), "There is no element named " + name), "";
            if (id == "act.drawstay" || id == "act.drawstayhere") stayPlayer(c, *d, *v->second);
            if (id == "act.drawstay") return "stay_" + std::to_string(at) + "(1, " + arg(c, *d, "where") + ", 0);" + tag + "\n";
            if (id == "act.drawstayhere") {
                const ElementPlace& p = v->second->variable.place;
                if (!p.on || p.screen) return issue(TriggerIssue::Level::Error, &c, d->param("drawing"), name + " has no place on the map. Put it on the map in the map's Elements mode"), "";
                return "stay_" + std::to_string(at) + "(0, " + std::to_string(p.x) + ", " + std::to_string(p.y) + ");" + tag + "\n";
            }
            if (raw(c, *d, "to") == "current" && noCurrentPlayer()) issue(TriggerIssue::Level::Warning, &c, d->param("to"), "\"the current player\" has a value only in For each player");
            const std::string who = (all ? std::string("255, ") : "getcurpl(), ") + std::to_string(at);
            if (id == "act.drawhide") return "sd_draw.sd_drawHide(" + who + ");" + tag + "\n";
            if (id == "act.drawshowhere") {
                const ElementPlace& p = v->second->variable.place;
                if (!p.on) return issue(TriggerIssue::Level::Error, &c, d->param("drawing"), name + " has no place on the map. Put it on the map in the map's Elements mode"), "";
                return "sd_draw.sd_drawShow(" + who + (p.screen ? ", 2, " : ", 3, ") + std::to_string(p.x) + ", " + std::to_string(p.y) + ");" + tag + "\n";
            }
            return "sd_draw.sd_drawShow(" + who + (id == "act.drawshow" ? ", 2, " + arg(c, *d, "x") + ", " + arg(c, *d, "y") : ", 1, " + arg(c, *d, "where") + ", 0") + ");" + tag + "\n";
        }
        if (id == "act.drawturn" || id == "act.drawsettext") {
            const bool says = id == "act.drawsettext";
            const int part = drawnPart(c, *d, says ? "label" : "button", !says);
            if (part < 0) return "";
            if (raw(c, *d, "to") == "current" && noCurrentPlayer()) issue(TriggerIssue::Level::Warning, &c, d->param("to"), "\"the current player\" has a value only in For each player");
            if (!says) return "sd_draw.sd_drawTurn(" + std::string(all ? "255, " : "getcurpl(), ") + std::to_string(part) + (raw(c, *d, "state") == "off" ? ", 1);" : ", 0);") + tag + "\n";
            // (each player's own values: the current player is the one who sees the text)
            const std::string text = raw(c, *d, "text");
            auto words = triggerTextParts(text);
            size_t letters = 0;
            for (auto& p : words)
                if (p.kind == TriggerTextPart::Kind::Words) p.text = drawLetters(p.text, drawnFont(raw(c, *d, "label"))), letters += p.text.size();
            if (letters >= size_t(kDrawSaid)) issue(TriggerIssue::Level::Error, &c, d->param("text"), "The text of a label has at most " + std::to_string(kDrawSaid - 1) + " letters");
            const std::string ready = triggerTextJoin(words);
            std::string fmt, values, before;
            playerLoops += all;
            differed = false;
            formatText(c, *d, fmt, values, before, &ready);
            if (differed) differLabels[raw(c, *d, "label")] = &c;
            labelVars[raw(c, *d, "label")].merge(varsIn(before + values));
            playerLoops -= all;
            fxRoom = std::max(fxRoom, textRoom(text));
            const std::string say = before + "sprintf(sd_drawNew, " + quote(fmt) + values + ");\nsd_draw.sd_drawSay(getcurpl(), " + std::to_string(drawings.saidOf(raw(c, *d, "label"))) + ", sd_drawNew);" + tag + "\n";
            if (!all) return say;
            const std::string n = std::to_string(++saidLoops);
            return "const sd_sayCp" + n + " = getcurpl();\nfor (var sd_say" + n + " = 0; sd_say" + n + " < 8; sd_say" + n + "++) {\n    if (playerexist(sd_say" + n + ") == 0) continue;\n    setcurpl(sd_say" + n + ");\n" +
                   indentLines(say, "    ") + "}\nsetcurpl(sd_sayCp" + n + ");\n";
        }
        if (drawBlock(id)) return issue(TriggerIssue::Level::Error, &c, -1, "This block can only be in an element (the Elements tab)"), "";
        if (id == "act.scrolllock") {  // the scroll speeds of this computer (each computer keeps its own copy)
            helpers.insert("scroll");
            const std::string m = raw(c, *d, "mode"), mode = m == "Disable" ? "0" : m == "Toggle" ? "2" : "1";
            return all ? "sd_scrollLock(" + mode + ");" + tag + "\n" : "if (IsUserCP()) { sd_scrollLock(" + mode + "); }" + tag + "\n";
        }
        if (id == "act.setloc" && raw(c, *d, "size") == "keep") {  // (else the block's code: setloc puts all four sides at the point)
            helpers.insert("locto");
            return "sd_locTo(" + arg(c, *d, "where") + ", " + arg(c, *d, "x") + ", " + arg(c, *d, "y") + ");" + tag + "\n";
        }
        if (id == "act.polarloc") {  // eudplib's lengthdir_256 (0 is up), as A point at a direction (val.dirx, val.diry)
            helpers.insert("polarloc");
            return "sd_polarLoc(" + arg(c, *d, "where") + ", " + arg(c, *d, "d") + ", " + arg(c, *d, "a") + ");" + tag + "\n";
        }
        if (id == "act.gamespeed") {
            helpers.insert("speed");
            return "sd_gameSpeed(" + arg(c, *d, "pct") + ");" + tag + "\n";
        }
        if (id == "act.ping") return std::string(all ? "MinimapPingAll(" : "MinimapPing(") + arg(c, *d, "where") + ");" + tag + "\n";
        // Buttons: a set's buttons are 20 bytes each (place, icon, when it shows, what it does, their values, the two
        // tooltips). The first change copies the set into the map (the game's own is not written), then writes there.
        if (id == "act.btnreplace") {
            helpers.insert("buttons");
            const std::string set = raw(c, *d, "set");
            buttonSets.insert(!set.empty() && set.find_first_not_of("0123456789") == std::string::npos ? std::to_string(std::atoi(set.c_str())) : std::string());
            return "sd_setButton(" + arg(c, *d, "set") + ", " + arg(c, *d, "index") + ", " + arg(c, *d, "button") + ");" + tag + "\n";
        }
        if (id == "act.unitbuttons") {  // the unit's entry gets the set's count and buttons
            const std::string u = arg(c, *d, "unit"), s = arg(c, *d, "set");
            helpers.insert("unitbuttons");
            return "sd_unitButtons(" + u + ", " + s + ");" + tag + "\n";
        }
        // EUD Editor 3's BtnRefresh: a unit made for an instant has the game build the card again. The unit is a
        // Kakaru of Player 8 (a unit of Player 12 does not do it in Remastered), at Anywhere; its remove timer
        // takes it away on the next frame. Its StarEdit availability flags (units.dat, 0x661518 + 2 * 94) allow it for
        // the CreateUnit and are put back after it (made or not). Nothing is made when every unit slot is used.
        if (id == "act.refreshbuttons") {
            helpers.insert("refresh");
            return "sd_refreshButtons();" + tag + "\n";
        }
        // On the computers of the players who see the text: 1.
        const std::string fxHere = all ? "1" : "sd_tfxHere()";
        if (id == "act.textfx" || id == "act.textfxhide") {
            const auto frames = [&](const char* name, int unit) {  // (a number: its frames; a variable or a calculation: in the game)
                const std::string a = arg(c, *d, name);
                if (!a.empty() && a.size() < 7 && a.find_first_not_of("0123456789") == std::string::npos) return std::to_string((std::atoi(a.c_str()) * unit + 21) / 42);
                return "(" + a + ")" + (unit == 1 ? "" : " * " + std::to_string(unit)) + " / 42";
            };
            const auto choice = [&](const char* name, int n) {
                if (n < 0) issue(TriggerIssue::Level::Error, &c, d->param(name), "Select a choice");
                return std::to_string(std::max(0, n));
            };
            const std::string where = raw(c, *d, "where");
            const bool line = where.rfind("line", 0) == 0 && where.size() > 4;
            if (!line) issue(TriggerIssue::Level::Error, &c, d->param("where"), "Select a message line");
            const std::string at = fxHere + ", " + (line ? where.substr(4) : "0") + ", ", out = choice("out", textFxOut(raw(c, *d, "out")));
            if (id == "act.textfxhide") return "sd_tfxHide(" + at + out + ", " + frames("ms", 1) + ");" + tag + "\n";
            std::string fmt, values, before;
            formatText(c, *d, fmt, values, before);
            fxRoom = std::max(fxRoom, textRoom(raw(c, *d, "text")));
            // (every computer makes the text: a value in it that changes the game, as a random number, does so on all of them)
            return before + "sprintf(sd_tfxNew, " + quote(fmt) + values + ");" + tag + "\nsd_tfxShow(" + at + choice("in", textFxIn(raw(c, *d, "in"))) + ", " +
                   choice("hold", textFxHold(raw(c, *d, "hold"))) + ", " + out + ", " + choice("colors", textFxColors(raw(c, *d, "colors"))) + ", " + std::to_string(textFxShades(raw(c, *d, "colors"))) + ", " + frames("ms", 1) + ", " + frames("s", 1000) + ");\n";
        }
        if (id == "act.menushow" || id == "act.menuhide") {
            const bool show = id == "act.menushow";
            const int n = show ? menuNumber(c, *d) : 0;
            if (show && !n) return "";
            if (raw(c, *d, "to") == "current" && noCurrentPlayer())
                issue(TriggerIssue::Level::Warning, &c, d->param("to"), "\"the current player\" has a value only in For each player");
            menuBlocks = true;
            const std::string call = "sd_menuShow(";
            if (all) return "for (var plMenu = 0; plMenu < 8; plMenu++) " + call + "plMenu, " + std::to_string(n) + ");" + tag + "\n";
            return call + "getcurpl(), " + std::to_string(n) + ");" + tag + "\n";
        }
        if (id == "act.cardshow" || id == "act.cardback" || id == "act.cardset" || id == "act.cardreset") {
            const bool gives = id == "act.cardset" || id == "act.cardreset";
            const int n = d->param("card") >= 0 ? cardNumber(c, *d) : 0;
            if (d->param("card") >= 0 && !n) return "";
            if (raw(c, *d, "to") == "current" && noCurrentPlayer())
                issue(TriggerIssue::Level::Warning, &c, d->param("to"), "\"the current player\" has a value only in For each player");
            cardBlocks = true;
            if (const std::string type = gives ? raw(c, *d, "unit") : ""; !type.empty() && type.size() < 4 && type.find_first_not_of("0123456789") == std::string::npos && std::atoi(type.c_str()) >= kCardSets)
                issue(TriggerIssue::Level::Error, &c, d->param("unit"), "This unit type cannot show a command card. Use another unit type");
            const std::string unit = gives ? arg(c, *d, "unit") : "", end = std::to_string(n) + ");" + tag + "\n";
            const auto call = [&](const std::string& p) { return gives ? "sd_cardGive(" + p + ", " + unit + ", " + end : "sd_cardShow(" + p + ", " + end; };
            return all ? "for (var plCard = 0; plCard < 8; plCard++) " + call("plCard") : call("getcurpl()");
        }
        if (id == "act.clearmessages") {  // a text that shows nothing on each of the 11 message lines (not the center line)
            helpers.insert("clearmsg");
            return (textFx ? "sd_tfxStopAll(" + fxHere + ");\n" : std::string()) + std::string(all ? "sd_clearMessagesAll();" : "sd_clearMessages();") + tag + "\n";
        }
        // A text variable that a block changes (each player has their own text: the block changes the current player's).
        auto textVar = [&](const char* param) -> std::string {
            const std::string name = raw(c, *d, param);
            const auto it = vars.find(name);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::Text || !it->second->variable.holds.empty()) {
                issue(TriggerIssue::Level::Error, &c, d->param(param), name.empty() ? "Select a text variable" : name + " is not a text variable");
                return "";
            }
            return triggerVariableCode(name);
        };
        if (id == "act.text.set" || id == "act.text.add") {
            const std::string v = textVar("var");
            if (v.empty()) return "";
            std::string fmt, values, before;
            formatText(c, *d, fmt, values, before);
            // The letters that the block always writes (its words, and 1 for each number): more than the variable's
            // maximum length writes past its buffer in the game.
            size_t letters = 0;
            for (const auto& p : triggerTextParts(raw(c, *d, "text"))) {
                const auto tv = p.kind == TriggerTextPart::Kind::Expression ? vars.find(p.text) : vars.end();
                letters += p.kind == TriggerTextPart::Kind::Words ? p.text.size() : tv != vars.end() && tv->second->variable.kind == TriggerVariable::Kind::Text ? 0 : 1;
            }
            const std::string name = raw(c, *d, "var");
            const int room = std::clamp(vars.find(name)->second->variable.size, 1, TriggerVariable::kTextRoomMax);
            if (letters > size_t(room))
                issue(TriggerIssue::Level::Error, &c, d->param("text"), "The text has " + std::to_string(letters) + " letters; the maximum length of " + name + " is " + std::to_string(room));
            if (id == "act.text.add") return before + v + ".appendf(" + quote(fmt) + values + ");" + tag + "\n";
            return before + v + ".insertf(0, " + quote(fmt) + values + ");" + tag + "\n" + v + ".append(\"\");\n";
        }
        if (id == "act.unitnamevar") {  // the name is a map string: the text variable's own (it follows the variable)
            const std::string v = textVar("var");
            return v.empty() ? std::string() : "TrgUnit(" + arg(c, *d, "unit") + ").nameString = " + v + ".StringIndex;" + tag + "\n";
        }
        if (id.rfind("act.lb.", 0) == 0 && d->param("label") >= 0) {  // the label: a text, or a text variable alone
            const std::vector<TriggerTextPart> parts = triggerTextParts(raw(c, *d, "label"));
            const auto tv = parts.size() == 1 && parts[0].kind == TriggerTextPart::Kind::Expression ? vars.find(parts[0].text) : vars.end();
            std::string label, words;
            if (tv != vars.end() && tv->second->variable.kind == TriggerVariable::Kind::Text) {
                label = triggerVariableCode(parts[0].text) + ".StringIndex";
            } else {
                for (const TriggerTextPart& p : parts) {
                    if (p.kind == TriggerTextPart::Kind::Words) words += p.text;
                    else issue(TriggerIssue::Level::Error, &c, d->param("label"), "A leaderboard's label is a text, or one text variable alone. Put the text with its values in a text variable first");
                }
                label = words.empty() ? "0" : quote(words);  // (string 0: no text)
            }
            if (id.rfind("act.lb.control", 0) == 0 || id.rfind("act.lb.goalcontrol", 0) == 0) boardOfUnits = true, boardOfOne |= localDepth > 0, boardsCheck(c);
            else if (localDepth) boardOfOne = true, boardsCheck(c);  // (Run local block: for some players only)
            if (d->param("to") >= 0 && !toAll(c, *d)) return boardFor(c, *d, label) + tag + "\n";
            std::string code = d->code;
            const size_t at = code.find("{label}");
            code.replace(at, 7, "{}");  // (fill leaves {}: the label is not one of its values)
            code = fill(c, *d, code);
            return code.replace(code.find("{}"), 2, label) + ";" + tag + "\n";
        }
        if (id == "act.lb.greed" && localDepth) boardOfOne = true, boardsCheck(c);
        if (id == "act.lb.greed" && !toAll(c, *d)) return boardFor(c, *d, "0") + tag + "\n";
        if (id == "act.text.clear") {
            const std::string v = textVar("var");
            return v.empty() ? std::string() : v + ".insert(0, \"\");" + tag + "\n" + v + ".append(\"\");\n";
        }
        if (id == "act.settbl" || id == "act.unitname") {  // a text of the game (stat_txt.tbl) written again, on every computer or in one language
            std::string fmt, values, before;
            formatText(c, *d, fmt, values, before);
            // A unit type's name is the text with the unit type's number + 1.
            const std::string s = id == "act.unitname" ? arg(c, *d, "unit") + " + 1" : arg(c, *d, "string"), lang = raw(c, *d, "lang");
            if (id == "act.settbl" && isNumber(s) && std::atoi(s.c_str()) < 1) issue(TriggerIssue::Level::Error, &c, d->param("string"), "Select a text of the game");
            std::string set = "settblf(" + s + ", 0, " + quote(fmt) + values + ");";
            // eudplib writes a text in groups of 4 bytes and fills the last group with a thin space (3 bytes) before
            // the end of the text. A text of plain letters with no values has a known length: the end goes right after
            // its last letter, so no fill shows.
            const std::string plain = raw(c, *d, "text");
            if (values.empty() && !plain.empty() && plain.find_first_of("{}\\") == std::string::npos &&
                std::all_of(plain.begin(), plain.end(), [](unsigned char ch) { return ch >= 0x20 && ch < 0x7F; }))
                set += " bwrite(GetTBLAddr(" + s + ") + " + std::to_string(plain.size()) + ", 0);";
            if (lang.empty() || lang == "any") return before + set + tag + "\n";
            return before + "if (LocalLocale == " + lang + ") {" + tag + "\n    " + set + "\n}\n";
        }
        if (id == "act.groupadd") {
            const std::string g = raw(c, *d, "group");
            auto it = vars.find(g);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::UnitGroup) {
                issue(TriggerIssue::Level::Error, &c, d->param("group"), g.empty() ? "Select a unit group" : g + " is not a unit group");
                return "";
            }
            helpers.insert("groups");
            return "sd_groupAdd(" + triggerVariableCode(g) + ", " + std::to_string(std::clamp(it->second->variable.size, 1, 1700)) + ", " +
                   unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ");" + tag + "\n";
        }
        if (id == "act.foreachgroup") {  // each unit of the group; one that died (or whose slot has a new unit) leaves it
            const std::string g = raw(c, *d, "group");
            auto it = vars.find(g);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::UnitGroup) {
                issue(TriggerIssue::Level::Error, &c, d->param("group"), g.empty() ? "Select a unit group" : g + " is not a unit group");
                return "";
            }
            const std::string a = triggerVariableCode(g);
            ++unitLoops, ++loops;
            const std::string n = std::to_string(unitLoops), each = body(c, 0), dies = body(c, 1);
            --unitLoops, --loops;
            const std::string i = "gi" + n, cu = "cu" + n;
            return "{" + tag + "\n    var " + i + " = 0;\n    while (" + i + " < " + a + "[0]) {\n        const " + cu + " = CUnit.from_ptr(" + a + "[1 + 2 * " + i +
                   "]);\n        if (" + cu + ".order == 0 || " + cu + ".uniquenessIdentifier != " + a + "[2 + 2 * " + i + "]) {  // it died\n" +
                   indentLines(dies, "        ") + "            const last" + n + " = " + a + "[0] - 1;\n            " + a + "[1 + 2 * " + i + "] = " + a +
                   "[1 + 2 * last" + n + "];\n            " + a + "[2 + 2 * " + i + "] = " + a + "[2 + 2 * last" + n + "];\n            " + a + "[0] = last" + n +
                   ";\n            continue;\n        }\n" + indentLines(each, "    ") + "        " + i + " += 1;\n    }\n}\n";
        }
        if (id == "act.foreachplayerof") {  // each player in the game of a kind, race and force (as the game has them)
            const std::string kind = raw(c, *d, "kind"), race = raw(c, *d, "race"), force = raw(c, *d, "force");
            ++playerLoops, ++loops;
            const std::string n = std::to_string(playerLoops), b = body(c, 0);
            --playerLoops, --loops;
            const std::string pl = "pl" + n;
            std::string test = "playerexist(" + pl + ")";
            // The kind is saved as the map has it (6 human, 5 computer). In a game, a slot that a human plays is 2 and
            // one that a computer plays is 1; rescuable (3) and neutral (7) stay. The force byte is 1 for Force 1.
            const std::string type = kind == "6" ? "2" : kind == "5" ? "1" : kind;
            if (!kind.empty() && kind != "any") test += " && bread(0x57EEE8 + 36 * " + pl + ") == " + type;
            if (!race.empty() && race != "any") test += " && bread(0x57EEE9 + 36 * " + pl + ") == " + race;
            if (!force.empty() && force != "any")
                test += " && bread(0x57EEEA + 36 * " + pl + ") == " + (isNumber(force) ? std::to_string(std::atoi(force.c_str()) + 1) : force);
            return "{" + tag + "\n    const cp" + n + " = getcurpl();\n    for (var " + pl + " = 0; " + pl + " < 8; " + pl + "++) {\n        if (" + test +
                   ") {" + (test.find("bread(") != std::string::npos ? "  // the player's type, race and force in a game: bytes 8, 9 and 10 of its slot (0x57EEE0, 36 bytes each)" : "") +
                   "\n            setcurpl(" + pl + ");\n" + indentLines(b, "        ") + "        }\n    }\n    setcurpl(cp" + n + ");\n}\n";
        }
        if (id == "act.share") {  // this computer's value, sent to every computer by MSQC: arrives a few frames later
            const int k = ++shares;
            const std::string s = "msqc_share" + std::to_string(k), into = raw(c, *d, "into");
            auto it = vars.find(into);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::PerPlayer) {
                issue(TriggerIssue::Level::Error, &c, d->param("into"), into.empty() ? "Select a player array" : into + " is not a player array");
                return "";
            }
            globals += "var " + s + "_local = 0;\nvar " + s + "_send = 0;\nconst " + s + "_recv = EUDArray(8);\n";  // (EUDArray: msqc.cpp)
            for (const char* part : {"_local", "_send", "_recv"})
                globals += "const _ns_" + s + part + " = EUDRegisterObjectToNamespace(\"" + s + part + "\", " + s + part + ");\n";
            perCycle += "    for (var p = 0; p < 8; p++) {  // " + into + ": what each computer sent\n        if (" + s + "_recv[p] != -1) " +
                        triggerVariableCode(into) + "[p] = " + s + "_recv[p];\n    }\n    " + s + "_send = 0;\n";
            return s + "_local = " + arg(c, *d, "value") + ";" + tag + "\n" + s + "_send = 1;\n";
        }
        // Commands as if a player gave them (eudplib's QueueGameCommand): sent from that player's computer, so every
        // computer gets them.
        if (id.rfind("act.qgc.", 0) == 0) {
            const std::string p = raw(c, *d, "player");
            const std::string who = p == "getcurpl()" || p == "CurrentPlayer" ? "IsUserCP()" : "getuserplayerid() == " + playerValue(c, d->param("player"), p);
            std::string cmd;
            if (id == "act.qgc.rightclick") cmd = "QueueGameCommand_RightClick((" + arg(c, *d, "x") + ") + (" + arg(c, *d, "y") + ") * 65536);";
            else if (id == "act.qgc.train") cmd = "QueueGameCommand_TrainUnit(" + arg(c, *d, "unit") + ");";
            else if (id == "act.qgc.select") {
                helpers.insert("select");
                cmd = "sd_select(" + unitAddr(unitRef(c, d->param("unit"), raw(c, *d, "unit"))) + ");";
            } else if (id == "act.qgc.ping") cmd = "QueueGameCommand_MinimapPing((" + arg(c, *d, "x") + ") + (" + arg(c, *d, "y") + ") * 65536);";
            else if (id == "act.qgc.pause") cmd = "QueueGameCommand_PauseGame();";
            else if (id == "act.qgc.resume") cmd = "QueueGameCommand_ResumeGame();";
            else return "";
            return "if (" + who + ") {" + tag + "\n    " + cmd + "\n}\n";
        }
        if (id == "act.showtext") {
            std::string fmt, values, before;
            formatText(c, *d, fmt, values, before);
            const std::string where = raw(c, *d, "where");
            if (where.rfind("line", 0) == 0)
                return before + (textFx ? "sd_tfxStop(" + fxHere + ", " + where.substr(4) + ");\n" : std::string()) + (all ? "printAllAt(" : "printAt(") + where.substr(4) + ", " + shown(quote(fmt)) + values + ");" + tag + "\n";
            if (where == "middle") return before + (all ? "eprintAll(" : "eprintf(") + quote(fmt) + values + ");" + tag + "\n";
            if (all && values.empty()) {  // printAll with no values shows the text as it is (not as a format): braces are single
                std::string plain;
                for (const auto& p : triggerTextParts(raw(c, *d, "text")))
                    if (p.kind == TriggerTextPart::Kind::Words) plain += p.text;
                return "printAll(" + shown(quote(plain)) + ");" + tag + "\n";
            }
            return before + (all ? "printAll(" : "println(") + shown(quote(fmt)) + values + ");" + tag + "\n";
        }
        // A text with values: as many values as the text has {} (two at most).
        auto textArgs = [&] {
            std::string out;
            const int n = d->textValues(c.args);
            if (triggerPlaceholders(raw(c, *d, "text")) > 2)
                issue(TriggerIssue::Level::Error, &c, d->param("text"), "The text has more than two {}. Use at most two: one for each value");
            for (int k = 0; k < n; ++k) out += ", " + arg(c, *d, k == 0 ? "a" : "b");
            return out;
        };
        if (id == "act.eprintf") return std::string(all ? "eprintAll(" : "eprintf(") + arg(c, *d, "text") + textArgs() + ");" + tag + "\n";
        if (id == "act.print") return std::string(all ? "printAll(" : "println(") + shown(arg(c, *d, "text")) + textArgs() + ");" + tag + "\n";
        if (id == "act.setvar") {
            const std::string t = arg(c, *d, "var"), v = arg(c, *d, "value"), mod = raw(c, *d, "mod");
            return t + (mod == "Add" ? " += " : mod == "Subtract" ? " -= " : " = ") + v + ";" + tag + "\n";
        }
        if (id == "act.newvar") {  // (epScript keeps a variable to its brackets, and sets it each time the code gets there)
            const std::string name = raw(c, *d, "name"), type = raw(c, *d, "type"), from = raw(c, *d, "value"), var = triggerVariableCode(name);
            if (!variableName(name))
                return issue(TriggerIssue::Level::Error, &c, d->param("name"), name.empty() ? "Type a name" : "\"" + name + "\" cannot be a variable name: letters, digits and _ only"), "";
            if (vars.count(name)) return issue(TriggerIssue::Level::Error, &c, d->param("name"), "Another variable has the name " + name + ". Give this one a different name"), "";
            if (type != "UnitRef") return "var " + var + " = " + arg(c, *d, "value") + ";" + tag + "\n";
            if (from.empty()) return "var " + var + ": CUnit = 0;" + tag + "\nvar " + var + "_gen = 0;\n";
            const int vi = d->param("value");
            const std::string ref = unitRef(c, vi, from), gen = unitGenNow(c, vi, from);
            return "var " + var + ": CUnit = " + (ref == "CUnit(0)" ? "0" : ref) + ";" + tag + "\nvar " + var + "_gen = " + gen + ";\n";
        }
        if (id == "act.setflag") {
            const std::string f = arg(c, *d, "flag"), st = raw(c, *d, "state");
            return f + (st == "Disable" ? " = 0;" : st == "Toggle" ? " = 1 - " + f + ";" : " = 1;") + tag + "\n";
        }
        if (id == "act.random") {
            const std::string t = arg(c, *d, "var"), lo = arg(c, *d, "lo"), hi = arg(c, *d, "hi");
            return t + " = " + lo + " + rand() % (" + hi + " - " + lo + " + 1);" + tag + "\n";
        }
        if (id == "act.setunitvartarget") {  // the unit its order is on (CUnit 0x5C), or no unit
            const std::string var = arg(c, *d, "var"), gen = unitGen(raw(c, *d, "var")), from = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), from);
            const std::string read = "dwread(" + unitAddr(u) + " + 0x5C)";
            const std::string ot = unitGen(from).empty() ? "    const ot = " + read + ";\n" : "    var ot = 0;\n    if (" + unitLives(u, from) + ") ot = " + read + ";\n";
            return "{" + tag + "\n" + ot + "    if (ot == 0) {\n        " + var + " = 0;\n        " + gen +
                   " = 0;\n    } else {\n        " + var + " = CUnit.from_ptr(ot);\n        " + gen + " = " + unitRead(raw(c, *d, "var"), var) + ".uniquenessIdentifier;\n    }\n}\n";
        }
        if (id == "act.setunitvar") {
            const std::string var = arg(c, *d, "var"), from = raw(c, *d, "unit");
            const std::string gen = unitGenNow(c, d->param("unit"), from);
            const std::string value = unitEpd(c, *d);
            return var + " = " + value + ";" + tag + "\n" + unitGen(raw(c, *d, "var")) + " = " + gen + ";\n";
        }
        if (id == "act.if" || id == "act.ifthen") {  // (If: no Else)
            std::string cond = c.lists.empty() ? "" : conditions(c.lists[0], "&&");
            if (cond.empty()) cond = "Never()";
            std::string out = "if (" + cond + ") {" + tag + "\n" + body(c, 1) + "}";
            const std::string otherwise = body(c, 2);
            if (!otherwise.empty()) out += " else {\n" + otherwise + "}";
            return out + "\n";
        }
        if (id == "act.repeat") {
            const std::string n = arg(c, *d, "n");
            ++counters, ++loops;
            const std::string v = "rp" + std::to_string(counters), b = body(c, 0);
            --counters, --loops;
            return "for (var " + v + " = 0; " + v + " < " + n + "; " + v + "++) {" + tag + "\n" + b + "}\n";
        }
        if (id == "act.while") {
            const std::string limit = arg(c, *d, "limit"), w = "wl" + std::to_string(++timers);
            ++whileDepth;
            std::string cond = c.lists.empty() ? "" : conditions(c.lists[0], "&&");
            if (cond.empty()) cond = "Always()";
            ++loops;
            const std::string inner = body(c, 1);
            --loops, --whileDepth;
            return "{" + tag + "\n    var " + w + " = 0;\n    while (" + w + " < " + limit + ") {\n        if (!(" + cond + ")) break;\n        " + w + "++;\n" +
                   indentLines(inner, "    ") + "    }\n}\n";
        }
        if (id == "act.alliance" && d->param("who") >= 0) {
            const std::string who = raw(c, *d, "who"), toward = raw(c, *d, "player");
            const bool other = !whoExpr(c, *d).empty() || (!who.empty() && who != "CurrentPlayer");
            if (other && (toward == "CurrentPlayer" || toward == "Foes" || toward == "Allies"))
                issue(TriggerIssue::Level::Error, &c, d->param("player"),
                      "For another player, select the players here by number, or all players, or a force (the current player, allies and enemies change with the player)");
        }
        if (id == "act.foreachplayer") {
            const std::string group = raw(c, *d, "players");
            unsigned mask = 0;
            if (group == "AllPlayers") mask = 0xFF;
            else if (group.size() >= 2 && group[0] == 'P' && std::isdigit(static_cast<unsigned char>(group[1]))) {
                const int pn = std::atoi(group.c_str() + 1);
                if (pn >= 1 && pn <= 8) mask = 1u << (pn - 1);
            } else if (group.rfind("Force", 0) == 0) {
                mask = forceMask(group);
            }
            const int gi = d->param("players");
            const bool block = gi < int(c.argBlocks.size()) && !c.argBlocks[size_t(gi)].empty();
            std::string one;  // one player from a variable or a value
            if (block || (!mask && !group.empty() && !playerGroupName(group) && group != "CurrentPlayer" &&
                          !(group.size() >= 2 && group[0] == 'P' && std::isdigit(static_cast<unsigned char>(group[1])))))
                one = value(c, *d, gi);
            if (!mask && one.empty())
                issue(TriggerIssue::Level::Error, &c, gi, "For each player accepts all players, Player 1 to Player 8, or a force");
            ++playerLoops, ++loops;
            const std::string n = std::to_string(playerLoops), b = body(c, 0);
            --playerLoops, --loops;
            if (!one.empty())
                return "{" + tag + "\n    const cp" + n + " = getcurpl();\n    for (var pl" + n + " = " + one + "; pl" + n + " < 8; pl" + n + " = 8) {  // one turn\n        if (playerexist(pl" + n +
                       ")) {\n            setcurpl(pl" + n + ");\n" + indentLines(b, "        ") + "        }\n    }\n    setcurpl(cp" + n + ");\n}\n";
            char m[16];
            std::snprintf(m, sizeof m, "0x%02X", mask);
            return "{" + tag + "\n    const cp" + n + " = getcurpl();\n    for (var pl" + n + " = 0; pl" + n + " < 8; pl" + n + "++) {\n        if (((" + m + " >> pl" + n +
                   ") & 1) != 0 && playerexist(pl" + n + ")) {\n            setcurpl(pl" + n + ");\n" + indentLines(b, "        ") + "        }\n    }\n    setcurpl(cp" +
                   n + ");\n}\n";
        }
        // A unit loop's test of the unit `cu`: one unit type, or a group (Men, Buildings, Factories: the bit of the unit
        // type's Staredit Group Flags in units.dat, as the game's own triggers read a group); "" for Any unit.
        auto unitFilter = [&](const std::string& cu) -> std::string {
            const std::string unit = raw(c, *d, "unit"), own = std::string(effects ? "sd_fxOwns(" + cu + ".ptr) == 0" : "") + (effects && pictures ? " && " : "") + (pictures ? "sd_pictures.sd_pcOwns(" + cu + ".ptr) == 0" : ""),
                              also = own.empty() ? "" : own + " && ";
            if (unit == "Any unit" || unit == "229") return own;
            const char* flag = unit == "Men" || unit == "230" ? "Men" : unit == "Buildings" || unit == "231" ? "Building" : unit == "Factories" || unit == "232" ? "Factory" : nullptr;
            if (flag) return also + cu + ".unitType.groupFlags." + flag;  // units.dat's group flags
            return also + cu + ".unitType == " + arg(c, *d, "unit");
        };
        if (id == "act.cameranearest") {
            const std::string n = std::to_string(++nearestCameras), cu = "cn" + n, nx = "nx" + n, ny = "ny" + n, nd = "nd" + n, ux = "ux" + n, uy = "uy" + n;
            const std::string owner = raw(c, *d, "player"), at = arg(c, *d, "at"), where = arg(c, *d, "where"), key = all ? "8" : "getcurpl()";
            std::string filter = unitFilter(cu), loop = "EUDLoopCUnit()";
            const int pi = d->param("player");
            const bool block = pi < int(c.argBlocks.size()) && !c.argBlocks[size_t(pi)].empty();  // (a value from the game: the player's text is an old one)
            if (!block && owner.size() == 2 && owner[0] == 'P' && owner[1] >= '1' && owner[1] <= '8') loop = "EUDLoopPlayerCUnit(" + std::to_string(owner[1] - '1') + ")";
            else if (block || owner != "AllPlayers")
                if (const std::string f = ownerFilter(c, *d, cu, "Center the camera on the nearest unit accepts the units of one player or of all players"); !f.empty())
                    filter += (filter.empty() ? "" : " && ") + f;
            const int part = cameraPart(c, *d);
            const bool own = part && at == where;  // (nearest to the camera's location, which glides behind its unit: nearest to where that unit was)
            helpers.insert(own || part ? "camerasmooth" : "locpoint");
            if (!own) helpers.insert("locmid");
            return "{" + tag + "\n    const " + nx + " = " + (own ? "sd_camGoalX(" + key + ", " : "sd_locX(") + at + ");\n    const " + ny + " = " + (own ? "sd_camGoalY(" + key + ", " : "sd_locY(") + at +
                   ");\n    var " + nd + " = 0xFFFFFFFF;\n    var " + ux + " = 0;\n    var " + uy + " = 0;\n    foreach (" + cu + " : " + loop + ") {\n        if (" +
                   (filter.empty() ? "" : filter + " && ") + "!" + cu + ".is_dying()) {\n            const cx" + n + " = " + cu + ".posX;\n            const cy" + n + " = " + cu +
                   ".posY;\n            const dist" + n + " = (cx" + n + " - " + nx + ") * (cx" + n + " - " + nx + ") + (cy" + n + " - " + ny + ") * (cy" + n + " - " + ny +
                   ");\n            if (dist" + n + " < " + nd + ") {\n                " + nd + " = dist" + n + ";\n                " + ux + " = cx" + n + ";\n                " + uy + " = cy" + n +
                   ";\n            }\n        }\n    }\n    if (" + nd + " != 0xFFFFFFFF) " +
                   (part ? "sd_camGo(" + key + ", " + ux + ", " + uy + ", " + std::to_string(part) + ", " + where + ");" : "sd_locPoint(" + where + ", " + ux + ", " + uy + ");") + "\n    " +
                   (all ? "sd_centerViewAll(" : "CenterView(") + where + ");\n}\n";
        }
        if (id == "act.foreachunit") {
            const std::string owner = raw(c, *d, "player");
            ++unitLoops;
            const std::string n = std::to_string(unitLoops);
            std::string filter = unitFilter("cu" + n);
            std::string loop = "EUDLoopCUnit()";
            if (owner != "AllPlayers") {
                if (owner.size() >= 2 && owner[0] == 'P' && std::isdigit(static_cast<unsigned char>(owner[1])) && std::atoi(owner.c_str() + 1) <= 8)
                    loop = "EUDLoopPlayerCUnit(" + std::to_string(std::atoi(owner.c_str() + 1) - 1) + ")";  // only that player's units
                else if (const std::string f = ownerFilter(c, *d, "cu" + n, "For each unit accepts the units of one player or of all players"); !f.empty())
                    filter += (filter.empty() ? "" : " && ") + f;
            }
            ++loops;
            unitLoopOnePlayer.push_back(loop != "EUDLoopCUnit()");
            const std::string b = body(c, 0);
            unitLoopOnePlayer.pop_back();
            --loops;
            if (cost(c.lists.empty() ? std::vector<TriggerCall>{} : c.lists[0], 1) > 20)
                issue(TriggerIssue::Level::Warning, &c, -1, "Slow: the actions in it run for each unit (up to 1,700) each time. Keep them short");
            --unitLoops;
            return "foreach (cu" + n + " : " + loop + ") {" + tag + "\n" +
                   (filter.empty() ? b : "    if (" + filter + ") {\n" + indentLines(b, "    ") + "    }\n") + "}\n";
        }
        if (id == "act.foreachnewunit") {  // the units made since this loop last ran (EUDLoopNewCUnit)
            const std::string owner = raw(c, *d, "player");
            ++unitLoops;
            const std::string n = std::to_string(unitLoops);
            std::string filter = unitFilter("cu" + n);
            if (owner != "AllPlayers") {
                if (const std::string f = ownerFilter(c, *d, "cu" + n, "For each new unit accepts the units of one player or of all players"); !f.empty())
                    filter += (filter.empty() ? "" : " && ") + f;
            }
            ++loops;
            const std::string b = body(c, 0);
            --loops, --unitLoops;
            // The loop goes from the front of the list of units and ends after 2 units that it knows. Survive deadly hit keeps its units there.
            return "foreach (cu" + n + " : EUDLoopNewCUnit(" + (survives ? "100" : "") + ")) {" + tag + "\n" + (filter.empty() ? b : "    if (" + filter + ") {\n" + indentLines(b, "    ") + "    }\n") +
                   "}\n";
        }
        if (id == "act.forrange") {  // each number from a to b (EUDLoopRange); the counter is the number
            const std::string from = arg(c, *d, "from"), to = arg(c, *d, "to");
            ++counters, ++loops;
            const std::string v = "rp" + std::to_string(counters), b = body(c, 0);
            --counters, --loops;
            return "foreach (" + v + " : EUDLoopRange(" + from + ", (" + to + ") + 1)) {" + tag + "\n" + b + "}\n";
        }
        if (id == "act.effecthide") return "sd_fxHide(" + target(c, d->param("effect"), "EffectTarget", raw(c, *d, "effect")) + ");" + tag + "\n";
        if (id == "act.effectface") {
            const std::string e = target(c, d->param("effect"), "EffectTarget", raw(c, *d, "effect"));
            return "sd_fxShowTo(" + e + ", " + arg(c, *d, "where") + ", " + arg(c, *d, "a") + ");" + tag + "\n";
        }
        if (id == "act.effectshow" || id == "act.effectmove")
            return std::string(id == "act.effectshow" ? "sd_fxShow(" : "sd_fxPlace(") + target(c, d->param("effect"), "EffectTarget", raw(c, *d, "effect")) + ", " + arg(c, *d, "where") + ");" + tag + "\n";
        if (id == "act.once") return "once {" + tag + "\n" + body(c, 0) + "}\n";
        if (id == "act.local") {  // only on the current player's own computer (IsUserCP): for what only they see or hear
            // Every computer runs the same game: one that changes the game alone (units, resources, locations,
            // switches, deaths, the random numbers, the trigger list's timing) is no longer the same, and the game
            // desyncs. What only shows or plays here is safe; variables are safe only while nothing that changes
            // the game reads them.
            static const std::set<std::string> flow = {"act.if", "act.ifthen",        "act.repeat", "act.forrange", "act.foreachitem", "act.foreachplayer", "act.while",
                                                       "act.foreachunit", "act.foreachnewunit", "act.once", "act.local", "act.after", "act.every", "act.sequence",
                                                       "act.foreachselected"};  // (it reads the selection, which all computers have)
            // Data only this computer uses (what it draws or plays: images, strings, sounds, wireframes, buttons, names,
            // colors) is safe; what the game sends over the network or simulates is not.
            static const std::set<std::string> safe = {"act.comment", "act.donothing", "act.break",   "act.stop",
                                                       "act.unitcolor", "act.wireframe", "act.prop.image", "act.playername",
                                                       "act.btnreplace", "act.unitbuttons", "act.settbl", "act.unitname", "act.share", "act.newvar"};
            static const std::set<std::string> variables = {"act.setvar", "act.setflag", "act.listset", "act.setunitvar", "act.setunitvartarget", "act.timerdo", "act.timertime"};
            static const std::set<std::string> unknown = {"act.setmemory", "act.setmemoryx", "act.setmemoryepd", "act.setmemoryxepd", "act.bwrite",
                                                          "act.wwrite", "act.dwwrite", "act.raw", "act.runtrigger"};
            // A random number moves the game's random numbers: on one computer only, they are no longer the same.
            std::function<bool(const TriggerCall&)> random = [&](const TriggerCall& x) {
                if (x.def == "val.random" || x.def == "act.random") return true;
                if (ownHas(x, [](const TriggerCall& in, const TriggerDef&) { return in.def == "val.random" || in.def == "act.random" || in.def == "cond.chance"; })) return true;
                for (const auto& slot : x.argBlocks)
                    for (const auto& v : slot)
                        if (random(v)) return true;
                return false;
            };
            std::set<std::string> inside;  // the variables made in the block: only this computer has them
            if (!c.lists.empty())
                eachCall(const_cast<std::vector<TriggerCall>&>(c.lists[0]), [&](TriggerCall& x) {  // (only looked at)
                    if (x.def == "act.newvar") inside.insert(raw(x, *TriggerDef::find(x.def), "name"));
                });
            std::function<void(const std::vector<TriggerCall>&)> guard = [&](const std::vector<TriggerCall>& list) {
                for (const TriggerCall& in : list) {
                    if (!in.enabled) continue;
                    const TriggerDef* id2 = TriggerDef::find(in.def);
                    if (!id2) continue;
                    if (random(in)) {
                        issue(TriggerIssue::Level::Error, &in, -1,
                              "Run local block: a random number here changes the random numbers on this computer only, and the game desyncs. Make it outside");
                        continue;
                    }
                    std::function<bool(const TriggerCall&)> attacks = [&](const TriggerCall& x) {  // (its own code is made outside this block)
                        if (ownHas(x, [](const TriggerCall& y, const TriggerDef&) { return y.def == "cond.unitattacks"; })) return true;
                        for (const auto& slot : x.argBlocks)
                            for (const auto& v : slot)
                                if (attacks(v)) return true;
                        return false;
                    };
                    if (attacks(in))
                        issue(TriggerIssue::Level::Error, &in, -1, "Run local block: Unit attack started desyncs the game here. Check it outside the block");
                    // An own condition or value with an action that is no choice, loop or Return: it can change the game.
                    const auto changes = [&](const TriggerCall&, const TriggerDef& a) {
                        static const std::set<std::string> none = {"act.return", "act.returncond", "act.donothing", "act.comment", "act.stop"};
                        return !a.condition && !a.value && !a.own && !flow.count(a.id) && !a.has("local") && !none.count(a.id);
                    };
                    std::vector<const TriggerCall*> given;  // (the block, and the values in it)
                    const std::function<void(const TriggerCall&)> gather = [&](const TriggerCall& x) {
                        given.push_back(&x);
                        for (const auto& slot : x.argBlocks)
                            for (const auto& v : slot) gather(v);
                    };
                    gather(in);
                    for (const TriggerCall* x : given)
                        if (const TriggerDef* xd = TriggerDef::find(x->def); xd && xd->own && (xd->condition || xd->value) && ownHas(*x, changes))
                            issue(TriggerIssue::Level::Warning, &in, -1,
                                  "Run local block: it is not known what " + xd->title + " changes. Change only what this player sees, or the game desyncs");
                    if (id2->condition || id2->value) continue;
                    if (flow.count(id2->id)) {
                        for (size_t k = 0; k < in.lists.size(); ++k) guard(in.lists[k]);  // conditions too (a random number in them)
                        continue;
                    }
                    // (the game shows this text when a unit cannot be made, which all computers must try)
                    if (id2->id == "act.eprint" || id2->id == "act.eprintf" || (id2->id == "act.showtext" && raw(in, *id2, "where") == "middle"))
                        issue(TriggerIssue::Level::Error, &in, -1, "Run local block: a message in the middle of the screen desyncs the game. Put it outside, and select the players who see it");
                    else if (id2->has("blocking"))
                        issue(TriggerIssue::Level::Error, &in, -1, "Run local block: " + id2->title + " changes the player's wait time on this computer only, and the game desyncs");
                    else if (id2->has("local") || safe.count(id2->id) || id2->id.rfind("act.lb.", 0) == 0)
                        continue;  // only shows or plays something
                    else if (variables.count(id2->id) && (inside.count(raw(in, *id2, "var")) || inside.count(raw(in, *id2, "flag")))) continue;
                    else if (variables.count(id2->id)) {
                        localSets(in, *id2);
                        issue(TriggerIssue::Level::Warning, &in, -1,
                              "Run local block: the value changes on this computer only. Use it only for what this player sees: if a trigger that changes the game reads it, the game desyncs");
                    }
                    else if (id2->own || unknown.count(id2->id)) {
                        ownHas(in, [&](const TriggerCall& y, const TriggerDef& yd) { return variables.count(yd.id) ? localSets(y, yd), false : false; });
                        issue(TriggerIssue::Level::Warning, &in, -1,
                              "Run local block: it is not known what " + id2->title + " changes. Change only what this player sees, or the game desyncs");
                    } else
                        issue(TriggerIssue::Level::Error, &in, -1,
                              "Run local block: " + id2->title + " changes the game on this computer only: the other computers do not do it, and the game desyncs. Put it outside");
                }
            };
            if (!c.lists.empty()) guard(c.lists[0]);
            ++localDepth;
            const std::string b = body(c, 0);
            --localDepth;
            return "if (IsUserCP()) {" + tag + "\n" + b + "}\n";
        }
        if ((id == "act.sequence" || id == "act.after" || id == "act.every") && atMapStart)
            issue(TriggerIssue::Level::Warning, &c, -1,
                  d->title + " goes on only while its trigger runs again: in On map start or with Run once it runs once. Put it in a trigger in On every trigger cycle without Run once");
        if (id == "act.sequence") {
            // Steps: the actions between Pauses. Step k runs when the time since the start reaches the Pauses before
            // it; several steps that are due run in the same cycle. tm: the start (game tick + 1; 0: not started). The
            // times are compared in ms (a frame is 42 ms: game_time.h), so that no pause is rounded.
            const std::string tm = "tm" + std::to_string(++timers);
            globals += "var " + tm + " = 0;\nvar " + tm + "step = 0;\n";
            std::vector<std::vector<TriggerCall>> steps(1);
            std::vector<std::string> due{""};  // the seconds of the Pauses before the step
            const TriggerDef* pause = TriggerDef::find("act.pause");
            if (!c.lists.empty())
                for (const TriggerCall& in : c.lists[0]) {
                    if (in.def == "act.pause" && pause) {
                        due.push_back(due.back() + (due.back().empty() ? "(" : " + (") + arg(in, *pause, "s") + ")");
                        steps.emplace_back();
                    } else steps.back().push_back(in);
                }
            std::string out = "if (" + tm + "step < " + std::to_string(steps.size()) + ") {" + tag + "\n    if (" + tm + " == 0) " + tm + " = getgametick() + 1;\n";
            ++sequenceDepth;
            for (size_t k = 0; k < steps.size(); ++k)
                out += "    if (" + tm + "step == " + std::to_string(k) + (k ? " && (getgametick() + 1 - " + tm + ") * 42 >= (" + due[k] + ") * 1000" : "") + ") {\n        " + tm + "step = " +
                       std::to_string(k + 1) + ";\n" + indentLines(indentLines(actions(steps[k]), "    "), "    ") + "    }\n";
            --sequenceDepth;
            return out + "}\n";
        }
        if (id == "act.pause") {  // its place in a Sequence makes its code (above)
            issue(TriggerIssue::Level::Error, &c, -1, "Put Pause in a Sequence: outside one, it does nothing. To wait outside a Sequence, use After a delay.");
            return std::string();
        }
        if (id == "act.after" || id == "act.every") {
            // Times in ms: the game tick x 42 (a frame is 42 ms at Fastest: game_time.h). In frames, each interval would
            // be rounded (1 second is 23.81 frames) and At intervals would drift.
            const std::string tm = "tm" + std::to_string(++timers), ms = "(" + arg(c, *d, "s") + ") * 1000", now = "getgametick() * 42";
            const std::string b = body(c, 0);
            if (id == "act.every") {
                // The next time counts from the last due time, not from the tick the trigger ran on (triggers do not
                // run on every tick), so it does not drift over a long game (roadmap R14). The first time, or after
                // more than one interval missed (the trigger was off), it counts from now: no burst of runs.
                globals += "var " + tm + " = 0;\n";
                return "if (" + now + " >= " + tm + ") {" + tag + "\n    const " + tm + "f = " + ms + ";\n    if (" + tm + " == 0 || " + tm + " + " + tm +
                       "f <= " + now + ") " + tm + " = " + now + " + " + tm + "f;\n    else " + tm + " = " + tm + " + " + tm + "f;\n" + b + "}\n";
            }
            globals += "var " + tm + " = 0;\nvar " + tm + "done = 0;\n";
            return "if (" + tm + "done == 0) {" + tag + "\n    if (" + tm + " == 0) " + tm + " = " + now + " + " + ms + ";\n    else if (" + now + " >= " + tm +
                   ") {\n        " + tm + "done = 1;\n" + indentLines(b, "    ") + "    }\n}\n";
        }
        if (d->code.rfind("@prop ", 0) == 0) return property(c, *d, false) + tag + "\n";
        if (id == "act.createunitvar") {  // the slot it takes, then the unit
            const std::string var = arg(c, *d, "var");
            return var + " = CUnit.from_next();\nCreateUnit(1, " + arg(c, *d, "unit") + ", " + arg(c, *d, "where") + ", " + arg(c, *d, "player") +
                   ");" + tag + "\n" + unitGen(raw(c, *d, "var")) + " = " + unitRead(raw(c, *d, "var"), var) + ".uniquenessIdentifier;\n";
        }
        if (id == "act.printat") {
            return std::string(all ? "printAllAt(" : "printAt(") + arg(c, *d, "line") + ", " + shown(arg(c, *d, "text")) + textArgs() + ");" + tag + "\n";
        }
        if (id == "act.eprint") return std::string(all ? "eprintAll(" : "eprintln(") + arg(c, *d, "text") + ");" + tag + "\n";
        if (id == "act.runtrigger") {
            const std::string fn = arg(c, *d, "trigger");
            return fn.empty() ? std::string() : fn + "();" + tag + "\n";
        }
        if (id == "act.stop" || id == "act.return" || id == "act.returncond") {
            const TriggerNode::Own kind = inDefinition && trigger ? trigger->own : TriggerNode::Own::Action;
            const char* wrong = id == "act.return" && kind != TriggerNode::Own::Value            ? "Return a value works only in a value in Definitions"
                                : id == "act.returncond" && kind != TriggerNode::Own::Condition ? "Return true or false works only in a condition in Definitions"
                                                                                                : nullptr;
            if (wrong) return issue(TriggerIssue::Level::Error, &c, -1, wrong), std::string();
            const std::string result = id != "act.stop" ? " " + arg(c, *d, "value") : kind == TriggerNode::Own::Action ? "" : " 0";
            const std::string back = playerLoops > playerBase ? "setcurpl(cp" + std::to_string(playerBase + 1) + ");  // (as it was before For each player)\n" : "";
            if (id != "act.return" || back.empty()) return back + "return" + result + ";" + tag + "\n";
            // (the value first: it can be about the player of the loop)
            return "{\n    var sd_result =" + result + ";\n    " + back + "    return sd_result;" + tag + "\n}\n";
        }
        if (id == "act.break") {
            if (!loops) issue(TriggerIssue::Level::Error, &c, -1, "Put Leave the loop in a loop (Repeat, While, For each)");
            return "break;" + tag + "\n";
        }
        if (id == "act.displayat")
            return std::string(all ? "DisplayTextAllAt(" : "DisplayTextAt(") + arg(c, *d, "line") + ", " + shown(arg(c, *d, "text")) + ");" + tag + "\n";
        if (id == "act.upgrade") {
            const std::string a = upgradeAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "upgrade")), n = arg(c, *d, "n");
            const std::string mod = raw(c, *d, "mod");
            return "bwrite(" + a + ", " + (mod == "Add" ? "bread(" + a + ") + " + n : mod == "Subtract" ? "bread(" + a + ") - " + n : n) + ");" + tag + "\n";
        }
        if (id == "act.tech")
            return "bwrite(" + techAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "tech")) + ", " + arg(c, *d, "state") + ");" + tag + "\n";
        if (id == "act.listset") {
            const std::string item = listItem(c, *d), v = arg(c, *d, "value"), mod = raw(c, *d, "mod");
            return item + (mod == "Add" ? " += " : mod == "Subtract" ? " -= " : " = ") + v + ";" + tag + "\n";
        }
        if (id == "act.foreachitem") {
            const std::string list = arg(c, *d, "list");
            const auto it = vars.find(raw(c, *d, "list"));
            const int size = it != vars.end() ? triggerListSize(it->second->variable, vars) : 1;
            ++counters, ++loops;
            const std::string v = "rp" + std::to_string(counters), b = body(c, 0);
            --counters, --loops;
            return "for (var " + v + " = 0; " + v + " < " + std::to_string(size) + "; " + v + "++) {" + tag + "\n" + b + "}\n";
        }
        if (id == "act.setmemory" || id == "act.setmemoryx") {  // a fixed address outside what StarDraft knows: say so
            const std::string a = raw(c, *d, "addr");
            char* end = nullptr;
            const unsigned long long addr = a.empty() ? 0 : std::strtoull(a.c_str(), &end, 0);
            if (end && *end == 0 && !knownMemory(uint32_t(addr))) {
                char m[200];
                std::snprintf(m, sizeof m, "0x%06llX is outside the known tables (.dat data, deaths, locations, units, strings). A wrong address can crash the game", addr);
                issue(TriggerIssue::Level::Warning, &c, d->param("addr"), m);
            }
        }
        if (d->code.empty()) {
            issue(TriggerIssue::Level::Error, &c, -1, d->title + ": this block cannot be built yet");
            return "";
        }
        // A text of the map's string table that is empty (objectives above, a transmission's text or sound, the next
        // map, a leaderboard's label): string 0, no text. For "" eudplib gives the number of another text of the map.
        if (id == "act.transmission" || id == "act.nextscenario" || id.rfind("act.lb.", 0) == 0) {
            std::string code = d->code;
            for (const char* name : {"text", "label", "sound"})
                if (const size_t at = code.find("{" + std::string(name) + "}"); at != std::string::npos && d->param(name) >= 0 && raw(c, *d, name).empty())
                    code.replace(at, std::string(name).size() + 2, "0");
            return fill(c, *d, code) + ";" + tag + "\n";
        }
        return fill(c, *d, d->code) + ";" + tag + "\n";
    }

    // Changes to units that a For each unit loop goes through, and death counters used as numbers.
    void loopChecks(const TriggerCall& c, const TriggerDef& d) {
        const std::string& id = d.id;
        if (!unitLoopOnePlayer.empty()) {
            if (id == "act.killunitat" || id == "act.removeunitat" || id == "act.killall" || id == "act.removeall" || id == "act.giveunits")
                issue(TriggerIssue::Level::Warning, &c, -1,
                      d.title + " in For each unit changes the units that the loop goes through: the loop can miss units or stop. Do it after the loop, or "
                                "change only \"the unit\"");
            else if (unitLoopOnePlayer.back() && (id == "act.unitgive" || (id == "act.unitprop" && raw(c, d, "prop") == "owner")))
                issue(TriggerIssue::Level::Warning, &c, -1,
                      "The loop goes through the units of one player. A unit that goes to another player leaves that list: the loop can miss units or "
                      "stop. Loop through the units of all players");
        }
        if (id == "act.setdeaths" || id == "act.setdeathsx") {
            const std::string u = raw(c, d, "unit");
            if (isNumber(u) && realUnitTypes.count(std::atoi(u.c_str()))) {
                const size_t n = size_t(std::atoi(u.c_str()));
                const std::string name = n < map.unitNames.size() && !map.unitNames[n].empty() ? map.unitNames[n] : "unit type " + u;
                issue(TriggerIssue::Level::Warning, &c, d.param("unit"),
                      "The deaths of " + name + " also go up when a " + name + " dies in the game. To keep a number, use a variable");
            }
        }
    }

    // The .dat field whose memory stops a map (DatSchema::stopsMap) at an address ("" if none). An access takes the
    // whole dword.
    static std::vector<std::pair<uint32_t, uint32_t>> stoppedMemory() {  // all of it, in order
        std::vector<std::pair<uint32_t, uint32_t>> r;
        for (const DatSchema& s : DatSchema::all())
            for (const DatField& f : s.fields)
                if (s.stopsMap(f))
                    for (const auto& [lo, hi] : f.memoryRanges()) r.push_back({lo & ~3u, (hi + 3) & ~3u});
        std::sort(r.begin(), r.end());
        return r;
    }
    static std::string stopsMapMemory(uint32_t a) {
        for (const DatSchema& s : DatSchema::all())
            for (const DatField& f : s.fields) {
                if (!s.stopsMap(f)) continue;
                for (const auto& [lo, hi] : f.memoryRanges())
                    if (a >= (lo & ~3u) && a < ((hi + 3) & ~3u)) return f.name + " of " + s.name + ".dat";
            }
        return "";
    }

    // Whether a memory address is in a table StarDraft knows: the .dat data, and the game's main tables.
    static bool knownMemory(uint32_t a) {
        static const std::vector<std::pair<uint32_t, uint32_t>> ranges = [] {
            std::vector<std::pair<uint32_t, uint32_t>> r = {
                {0x58A364, 0x58A364 + 4 * 228 * 12},       // deaths
                {0x58DC60, 0x58DC60 + 20 * 255},           // locations
                {0x59CCA8, 0x59CCA8 + 336 * 1700},         // units
                {0x57EEEC, 0x57EEEC + 36 * 12},            // players
                {0x57F0F0, 0x57F0F0 + 4 * 12 * 2},         // minerals, gas
                {0x58D2B0, 0x58D2B0 + 46 * 12 + 15 * 12},  // upgrades (classic)
                {0x58CE24, 0x58CE24 + 24 * 12 * 2},        // tech (classic)
                {0x58F44A, 0x58F44A + 12 * 15 * 2},        // upgrades and tech (Brood War)
                {0x514178, 0x514178 + 4260},               // requirements
                {0x5187E8, 0x5187E8 + 12 * 250},           // button sets
                {0x6D5A30, 0x6D5A30 + 40290},              // stat_txt.tbl
            };
            for (const DatSchema& s : DatSchema::all())
                for (const DatField& f : s.fields)
                    for (const auto& range : f.memoryRanges()) r.push_back(range);
            return r;
        }();
        for (const auto& [lo, hi] : ranges)
            if (a >= lo && a < hi) return true;
        return false;
    }

    // A unit's EPD (what unit variables hold).
    std::string unitEpd(const TriggerCall& c, const TriggerDef& d) {
        const std::string v = raw(c, d, "unit");
        if (v == "the next created unit") return "CUnit.from_next()";
        if (v == "the unit") {
            if (!unitLoops) issue(TriggerIssue::Level::Error, &c, d.param("unit"), "\"the unit\" has a value only in For each unit, or in a command card button whose target is a unit");
            return "cu" + std::to_string(std::max(1, unitLoops));
        }
        const std::string ref = unitRef(c, d.param("unit"), v);  // a CUnit variable
        return ref == "CUnit(0)" ? "0" : ref;
    }

    static int cost(const std::vector<TriggerCall>& list, int units) {
        int sum = 0;
        for (const auto& c : list) {
            if (!c.enabled) continue;
            const TriggerDef* d = TriggerDef::find(c.def);
            if (!d) continue;
            int inner = 0;
            for (const auto& l : c.lists) inner += cost(l, units);
            int times = 1;
            auto argOf = [&](const char* name) {
                const int pi = d->param(name);
                return pi >= 0 && pi < int(c.args.size()) ? c.args[size_t(pi)] : std::string();
            };
            if (d->id == "act.foreachunit") {  // one player's units: about an eighth; a type filter: the blocks run for a sixteenth
                const std::string unit = argOf("unit"), owner = argOf("player");
                const bool one = owner.size() == 2 && owner[0] == 'P' && owner[1] >= '1' && owner[1] <= '8';
                const bool typed = !unit.empty() && unit != "229" && unit != "Any unit";
                const int n = one ? std::max(1, units / 8) : units;
                sum += d->cost + (typed ? n + inner * std::max(1, n / 16) : inner * n);
                continue;
            }
            if (d->id == "act.every") {  // once in the runs of its seconds (the triggers run each frame with EUD Turbo)
                const int s = std::atoi(argOf("s").c_str());
                if (s > 0) {
                    const int runs = int(framesOfSeconds(s));
                    sum += d->cost + (inner + runs - 1) / runs;
                    continue;
                }
            }
            if (d->id == "act.foreachnewunit") times = 4;
            else if (d->id == "act.forrange") times = 10;
            else if (d->id == "act.foreachplayer" || d->id == "act.foreachitem") times = 8;
            else if (d->id == "act.repeat" || d->id == "act.while") {
                const int pi = d->id == "act.repeat" ? d->param("n") : d->param("limit");
                times = pi >= 0 && pi < int(c.args.size()) ? std::max(1, std::atoi(c.args[size_t(pi)].c_str())) : 1;
            }
            sum += d->cost + inner * times;
        }
        return sum;
    }
};

}  // namespace

}  // namespace stardraft
