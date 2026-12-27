// The classic triggers as text, in SCMDraft 2's syntax (classic_text.h). The values of each condition and action come
// in SCMDraft's order; the tables below say, for each type, which field each value is in and how it reads.

#include "stardraft/classic_text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <type_traits>

#include "stardraft/strings.h"

namespace stardraft {

namespace {
#include "data/classic_text_units.inc"
#include "data/classic_text_ai.inc"

constexpr uint16_t kMask = 0x4353;          // "SC": a masked memory condition or action
constexpr uint32_t kDeathTable = 0x58A364;  // the address of the death counts (Memory: player = (address - this) / 4)
constexpr uint32_t kAnywhere = 64;

// --- What each value is -------------------------------------------------------------------------------------------

enum class T : uint8_t {
    Player, Unit, Location, Number, Comparison, Resource, Score, Switch, SwitchState, TextFlags, Text, Sound, NumUnits,
    Modifier, SwitchMod, StateMod, Order, Alliance, Script, Memory, Mask, MaskFlag,
    Quantity,  // a number of units: written as a number, read also as All (0)
    Props,     // the number of a set of unit properties (TrigEdit+: the set itself)
};
// The fields: ClassicField, and the ones that only Custom (and the flags) write.
enum class F : uint8_t { Location, Player, Amount, Unit, Comparison, Resource, Text, Wav, Time, Number, Modifier, Type, Flags, Padding, Internal };
struct Arg {
    T kind;
    F field;
};

uint32_t getField(const ClassicCondition& c, F f) {
    switch (f) {
    case F::Location: return c.location;
    case F::Player: return c.player;
    case F::Amount: return c.amount;
    case F::Unit: return c.unit;
    case F::Comparison: return c.comparison;
    case F::Resource: return c.resource;
    case F::Type: return c.type;
    case F::Flags: return c.flags;
    case F::Internal: return c.internal;
    default: return 0;
    }
}
void setField(ClassicCondition& c, F f, uint32_t v) {
    switch (f) {
    case F::Location: c.location = v; break;
    case F::Player: c.player = v; break;
    case F::Amount: c.amount = v; break;
    case F::Unit: c.unit = uint16_t(v); break;
    case F::Comparison: c.comparison = uint8_t(v); break;
    case F::Resource: c.resource = uint8_t(v); break;
    case F::Type: c.type = uint8_t(v); break;
    case F::Flags: c.flags = uint8_t(v); break;
    case F::Internal: c.internal = uint16_t(v); break;
    default: break;
    }
}
uint32_t getField(const ClassicAction& a, F f) {
    switch (f) {
    case F::Location: return a.location;
    case F::Player: return a.player;
    case F::Unit: return a.unit;
    case F::Text: return a.text;
    case F::Wav: return a.wav;
    case F::Time: return a.time;
    case F::Number: return a.number;
    case F::Modifier: return a.modifier;
    case F::Type: return a.type;
    case F::Flags: return a.flags;
    case F::Padding: return a.padding;
    case F::Internal: return a.internal;
    default: return 0;
    }
}
void setField(ClassicAction& a, F f, uint32_t v) {
    switch (f) {
    case F::Location: a.location = v; break;
    case F::Player: a.player = v; break;
    case F::Unit: a.unit = uint16_t(v); break;
    case F::Text: a.text = v; break;
    case F::Wav: a.wav = v; break;
    case F::Time: a.time = v; break;
    case F::Number: a.number = v; break;
    case F::Modifier: a.modifier = uint8_t(v); break;
    case F::Type: a.type = uint8_t(v); break;
    case F::Flags: a.flags = uint8_t(v); break;
    case F::Padding: a.padding = uint8_t(v); break;
    case F::Internal: a.internal = uint16_t(v); break;
    default: break;
    }
}

struct Def {
    const char* name;  // as SCMDraft writes it
    std::vector<Arg> args;
};
const Arg kPlayer{T::Player, F::Player}, kUnit{T::Unit, F::Unit}, kLoc{T::Location, F::Location}, kCmp{T::Comparison, F::Comparison},
    kAmount{T::Number, F::Amount};

// The conditions by type (SCMDraft's names and order; "" for a type it does not have: Custom).
const std::vector<Def>& conditionDefs() {
    static const Arg res{T::Resource, F::Resource}, score{T::Score, F::Resource};
    static const std::vector<Def> d = {
        {"", {}},
        {"Countdown Timer", {kCmp, kAmount}},
        {"Command", {kPlayer, kUnit, kCmp, kAmount}},
        {"Bring", {kPlayer, kUnit, kLoc, kCmp, kAmount}},
        {"Accumulate", {kPlayer, kCmp, kAmount, res}},
        {"Kill", {kPlayer, kUnit, kCmp, kAmount}},
        {"Command the Most", {kUnit}},
        {"Commands the Most At", {kUnit, kLoc}},
        {"Most Kills", {kUnit}},
        {"Highest Score", {score}},
        {"Most Resources", {res}},
        {"Switch", {{T::Switch, F::Resource}, {T::SwitchState, F::Comparison}}},
        {"Elapsed Time", {kCmp, kAmount}},
        {"", {}},  // (13: the briefing's; SCMDraft writes it as Never, which reads back as 23)
        {"Opponents", {kPlayer, kCmp, kAmount}},
        {"Deaths", {kPlayer, kUnit, kCmp, kAmount}},
        {"Command the Least", {kUnit}},
        {"Command the Least At", {kUnit, kLoc}},
        {"Least Kills", {kUnit}},
        {"Lowest Score", {score}},
        {"Least Resources", {res}},
        {"Score", {kPlayer, score, kCmp, kAmount}},
        {"Always", {}},
        {"Never", {}},
    };
    return d;
}
const std::vector<Arg> kMemoryCond = {{T::Memory, F::Player}, kCmp, kAmount};
const std::vector<Arg> kMemoryCondMasked = {{T::Memory, F::Player}, kCmp, kAmount, {T::Mask, F::Location}};
const std::vector<Arg> kCustomCond = {kLoc, kPlayer, kAmount, kUnit, {T::Number, F::Comparison}, {T::Number, F::Type},
                                      {T::Number, F::Resource}, {T::Number, F::Flags}, {T::MaskFlag, F::Internal}};

const std::vector<Def>& actionDefs() {
    static const Arg text{T::Text, F::Text}, wav{T::Sound, F::Wav}, time{T::Number, F::Time}, num{T::Number, F::Number},
        flags{T::TextFlags, F::Flags}, mod{T::Modifier, F::Modifier}, qty{T::Quantity, F::Modifier}, count{T::NumUnits, F::Modifier},
        state{T::StateMod, F::Modifier}, res{T::Resource, F::Unit}, score{T::Score, F::Unit}, loc2{T::Location, F::Number},
        player2{T::Player, F::Number}, script{T::Script, F::Number};
    static const std::vector<Def> d = {
        {"", {}},
        {"Victory", {}},
        {"Defeat", {}},
        {"Preserve Trigger", {}},
        {"Wait", {time}},
        {"Pause Game", {}},
        {"Unpause Game", {}},
        {"Transmission", {flags, text, kUnit, kLoc, mod, num, wav, time}},
        {"Play WAV", {wav, time}},
        {"Display Text Message", {flags, text}},
        {"Center View", {kLoc}},
        {"Create Unit with Properties", {kPlayer, kUnit, qty, kLoc, num}},
        {"Set Mission Objectives", {text}},
        {"Set Switch", {{T::Switch, F::Number}, {T::SwitchMod, F::Modifier}}},
        {"Set Countdown Timer", {mod, time}},
        {"Run AI Script", {script}},
        {"Run AI Script At Location", {script, kLoc}},
        {"Leader Board Control", {text, kUnit}},
        {"Leader Board Control At Location", {text, kUnit, kLoc}},
        {"Leader Board Resources", {text, res}},
        {"Leader Board Kills", {text, kUnit}},
        {"Leader Board Points", {text, score}},
        {"Kill Unit", {kPlayer, kUnit}},
        {"Kill Unit At Location", {kPlayer, kUnit, count, kLoc}},
        {"Remove Unit", {kPlayer, kUnit}},
        {"Remove Unit At Location", {kPlayer, kUnit, count, kLoc}},
        {"Set Resources", {kPlayer, mod, num, res}},
        {"Set Score", {kPlayer, mod, num, score}},
        {"Minimap Ping", {kLoc}},
        {"Talking Portrait", {kUnit, time}},
        {"Mute Unit Speech", {}},
        {"Unmute Unit Speech", {}},
        {"Leaderboard Computer Players", {state}},
        {"Leaderboard Goal Control", {text, kUnit, num}},
        {"Leaderboard Goal Control At Location", {text, kUnit, num, kLoc}},
        {"Leaderboard Goal Resources", {text, num, res}},
        {"Leaderboard Goal Kills", {text, kUnit, num}},
        {"Leaderboard Goal Points", {text, score, num}},
        {"Move Location", {kPlayer, kUnit, kLoc, loc2}},
        {"Move Unit", {kPlayer, kUnit, count, kLoc, loc2}},
        {"Leaderboard Greed", {num}},
        {"Set Next Scenario", {text}},
        {"Set Doodad State", {kPlayer, kUnit, kLoc, state}},
        {"Set Invincibility", {kPlayer, kUnit, kLoc, state}},
        {"Create Unit", {kPlayer, kUnit, qty, kLoc}},
        {"Set Deaths", {kPlayer, kUnit, mod, num}},
        {"Order", {kPlayer, kUnit, kLoc, loc2, {T::Order, F::Modifier}}},
        {"Comment", {text}},
        {"Give Units to Player", {kPlayer, player2, kUnit, count, kLoc}},
        {"Modify Unit Hit Points", {kPlayer, kUnit, num, qty, kLoc}},
        {"Modify Unit Energy", {kPlayer, kUnit, num, qty, kLoc}},
        {"Modify Unit Shield Points", {kPlayer, kUnit, num, qty, kLoc}},
        {"Modify Unit Resource Amount", {kPlayer, num, qty, kLoc}},
        {"Modify Unit Hanger Count", {kPlayer, kUnit, num, qty, kLoc}},
        {"Pause Timer", {}},
        {"Unpause Timer", {}},
        {"Draw", {}},
        {"Set Alliance Status", {kPlayer, {T::Alliance, F::Unit}}},
        {"Disable Debug Mode", {}},
        {"Enable Debug Mode", {}},
    };
    return d;
}
const std::vector<Arg> kMemoryAct = {{T::Memory, F::Player}, {T::Modifier, F::Modifier}, {T::Number, F::Number}};
const std::vector<Arg> kMemoryActMasked = {{T::Memory, F::Player}, {T::Modifier, F::Modifier}, {T::Number, F::Number}, {T::Mask, F::Location}};
const std::vector<Arg> kCustomAct = {kLoc,
                                     {T::Text, F::Text},
                                     {T::Sound, F::Wav},
                                     {T::Number, F::Time},
                                     kPlayer,
                                     {T::Number, F::Number},
                                     {T::Number, F::Unit},
                                     {T::Number, F::Type},
                                     {T::Number, F::Modifier},
                                     {T::Number, F::Flags},
                                     {T::Number, F::Padding},
                                     {T::MaskFlag, F::Internal}};

// The fixed words of the kinds that have them: value and word.
struct Word {
    uint32_t v;
    const char* w;
};
const std::vector<Word>& words(T k) {
    static const std::vector<Word> none, cmp{{0, "At least"}, {1, "At most"}, {10, "Exactly"}},
        res{{0, "ore"}, {1, "gas"}, {2, "ore and gas"}},
        score{{0, "Total"}, {1, "Units"}, {2, "Buildings"}, {3, "Units and buildings"}, {4, "Kills"}, {5, "Razings"}, {6, "Kills and razings"}, {7, "Custom"}},
        swState{{2, "set"}, {3, "not set"}}, mod{{7, "Set To"}, {8, "Add"}, {9, "Subtract"}},
        swMod{{4, "set"}, {5, "clear"}, {6, "toggle"}, {11, "randomize"}}, stMod{{4, "enabled"}, {5, "disabled"}, {6, "toggle"}},
        order{{0, "move"}, {1, "patrol"}, {2, "attack"}}, ally{{0, "Enemy"}, {1, "Ally"}, {2, "Allied Victory"}},
        mask{{kMask, "Enabled"}, {0, "Disabled"}};
    switch (k) {
    case T::Comparison: return cmp;
    case T::Resource: return res;
    case T::Score: return score;
    case T::SwitchState: return swState;
    case T::Modifier: return mod;
    case T::SwitchMod: return swMod;
    case T::StateMod: return stMod;
    case T::Order: return order;
    case T::Alliance: return ally;
    case T::MaskFlag: return mask;
    default: return none;
    }
}

// More words that the text may have (other editors' and older names): normalized word, value.
struct Alias {
    T kind;
    const char* w;
    uint32_t v;
};
const Alias kAliases[] = {
    {T::Comparison, "ATLEAST", 0}, {T::Comparison, "ATMOST", 1}, {T::Comparison, "EXACTLY", 10},
    {T::Resource, "MINERALS", 0}, {T::Resource, "ORE", 0}, {T::Resource, "GAS", 1}, {T::Resource, "OREANDGAS", 2},
    {T::SwitchState, "SET", 2}, {T::SwitchState, "NOTSET", 3}, {T::SwitchState, "CLEARED", 3}, {T::SwitchState, "CLEAR", 3},
    {T::Modifier, "SETTO", 7}, {T::Modifier, "ADD", 8}, {T::Modifier, "SUBTRACT", 9},
    {T::SwitchMod, "SET", 4}, {T::SwitchMod, "CLEAR", 5}, {T::SwitchMod, "TOGGLE", 6}, {T::SwitchMod, "RANDOMIZE", 11},
    {T::StateMod, "ENABLED", 4}, {T::StateMod, "ENABLE", 4}, {T::StateMod, "DISABLED", 5}, {T::StateMod, "DISABLE", 5},
    {T::StateMod, "TOGGLE", 6},
    {T::MaskFlag, "ENABLED", kMask}, {T::MaskFlag, "DISABLED", 0},
};

const char* kGroupNames[27] = {"Player 1", "Player 2", "Player 3", "Player 4", "Player 5", "Player 6", "Player 7",
                               "Player 8", "Player 9", "Player 10", "Player 11", "Player 12", "unknown/unused",
                               "Current Player", "Foes", "Allies", "Neutral Players", "All players", "Force 1",
                               "Force 2", "Force 3", "Force 4", "22", "23", "24", "25", "Non Allied Victory Players"};

// A word as the reader compares it: upper case, no spaces.
std::string norm(const std::string& s) {
    std::string o;
    for (char ch : s)
        if (!std::isspace(static_cast<unsigned char>(ch))) o += char(std::toupper(static_cast<unsigned char>(ch)));
    return o;
}

std::string hex8(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08X", v);
    return b;
}

// --- Writing -------------------------------------------------------------------------------------------------------

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF (a text that is not: its high bytes as \xHH, so
// that the whole text stays UTF-8).
bool validUtf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        if (b < 0x80) {
            ++i;
            continue;
        }
        const int n = b >= 0xF0 && b <= 0xF4 ? 3 : b >= 0xE0 && b <= 0xEF ? 2 : b >= 0xC2 && b <= 0xDF ? 1 : -1;
        if (n < 0 || i + size_t(n) >= s.size()) return false;
        uint32_t c = b & (n == 1 ? 0x1Fu : n == 2 ? 0x0Fu : 0x07u);
        for (int k = 1; k <= n; ++k) {
            const unsigned char t = static_cast<unsigned char>(s[i + size_t(k)]);
            if ((t & 0xC0) != 0x80) return false;
            c = c << 6 | (t & 0x3Fu);
        }
        if ((n == 2 && c < 0x800) || (n == 3 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c <= 0xDFFF)) return false;
        i += size_t(n) + 1;
    }
    return true;
}

std::string quote(const std::string& s) {
    const bool utf8 = validUtf8(s);
    std::string o = "\"";
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c == '"') o += "\\\"";
        else if (c == '\\') o += "\\\\";
        else if (c < 32 || c == 127 || (c >= 128 && !utf8)) {
            char b[8];
            std::snprintf(b, sizeof b, "\\x%02X", c);
            o += b;
        } else {
            o += ch;
        }
    }
    return o + "\"";
}

class Writer {
public:
    virtual ~Writer() = default;
    Writer(const StringTable& strings, const ClassicTextNames& names) : strings_(strings), names_(names) {}

    virtual std::string trigger(const ClassicTrigger& t) const {
        std::string o = "Trigger(";
        bool first = true;
        for (int g = 0; g < kClassicGroups; ++g) {
            const uint8_t v = t.players[size_t(g)];
            if (!v) continue;
            if (!first) o += ',';
            first = false;
            o += player(uint32_t(g));
            if (v != 1) o += ":" + std::to_string(v);
        }
        o += "){\nConditions:";
        for (int i = 0; i < kClassicConditions && t.conditions[size_t(i)].type; ++i) o += "\n" + line(t.conditions[size_t(i)]);
        o += "\n\nActions:";
        for (int i = 0; i < int(t.actions.size()) && i < kClassicActions && t.actions[size_t(i)].type; ++i)
            o += "\n" + line(t.actions[size_t(i)]);
        if (t.flags) {
            o += "\n\nFlags:\n";
            for (int b = 31; b >= 0; --b) o += (t.flags >> b) & 1 ? '1' : '0';
            o += ';';
        }
        return o + "\n}\n\n//-----------------------------------------------------------------//\n\n";
    }

    virtual std::string line(const ClassicCondition& c) const {
        const std::vector<Arg>* args = nullptr;
        std::string name;
        if (c.type == 15 && c.player > 28 && c.unit == 0) {
            const bool masked = c.internal == kMask;
            name = masked ? "Memory Masked" : "Memory", args = masked ? &kMemoryCondMasked : &kMemoryCond;
        } else if (c.type < conditionDefs().size() && *conditionDefs()[c.type].name && c.internal != kMask) {
            name = conditionDefs()[c.type].name, args = &conditionDefs()[c.type].args;
        } else {
            name = "Custom", args = &kCustomCond;
        }
        std::string o = std::string(c.flags & 2 ? ";\t" : "\t") + name + "(";
        for (size_t k = 0; k < args->size(); ++k) o += (k ? ", " : "") + value((*args)[k].kind, getField(c, (*args)[k].field), c.flags);
        return o + ");";
    }
    virtual std::string line(const ClassicAction& a) const {
        const std::vector<Arg>* args = nullptr;
        std::string name;
        if (a.type == 45 && a.player > 28 && a.unit == 0) {
            const bool masked = a.internal == kMask;
            name = masked ? "Set Memory Masked" : "Set Memory", args = masked ? &kMemoryActMasked : &kMemoryAct;
        } else if (a.type < actionDefs().size() && *actionDefs()[a.type].name && a.internal != kMask) {
            name = actionDefs()[a.type].name, args = &actionDefs()[a.type].args;
        } else {
            name = "Custom", args = &kCustomAct;
        }
        std::string o = std::string(a.flags & 2 ? ";\t" : "\t") + name + "(";
        for (size_t k = 0; k < args->size(); ++k) o += (k ? ", " : "") + value((*args)[k].kind, getField(a, (*args)[k].field), a.flags);
        return o + ");";
    }

protected:
    std::string player(uint32_t g) const {
        if (g >= 18 && g <= 21 && size_t(g - 18) < names_.forces.size() && !names_.forces[g - 18].empty()) {
            // (a name that reads as another player: a group's, an earlier force's, P1-P12, All players: the number)
            const std::string& f = names_.forces[g - 18];
            const std::string n = norm(f);
            bool other = n == "ALLPLAYER" || n == "ALLPLAYERS" || n.empty() || n.find_first_not_of("0123456789") == std::string::npos ||
                         (n.size() > 1 && n[0] == 'P' && n.find_first_not_of("0123456789", 1) == std::string::npos);
            for (uint32_t k = 0; k < 27 && !other; ++k) other = k != g && norm(kGroupNames[k]) == n;
            for (uint32_t k = 18; k < g && !other; ++k) other = size_t(k - 18) < names_.forces.size() && norm(names_.forces[k - 18]) == n;
            return other ? std::to_string(g) : quote(f);
        }
        if (g < 27) return quote(kGroupNames[g]);
        return std::to_string(g);
    }
    std::string location(uint32_t l) const {
        if (l == 0) return "No Location";
        const std::string n = l < names_.locations.size() ? names_.locations[l] : std::string();
        if (n.empty()) return l == kAnywhere ? "\"Anywhere\"" : std::to_string(l);
        for (uint32_t k = 1; k < l; ++k)  // (a name that an earlier location has too reads as that one: the number)
            if (names_.locations[k] == n) return std::to_string(l);
        return quote(n);
    }
    std::string switchName(uint32_t s) const {
        const std::string n = s < names_.switches.size() ? names_.switches[s] : std::string();
        if (s > 255) return std::to_string(s);
        if (n.empty()) {
            const std::string d = "Switch" + std::to_string(s + 1);
            for (const std::string& o : names_.switches)
                if (o == d) return std::to_string(s);  // (a switch named so reads as that one)
            return "\"" + d + "\"";
        }
        for (uint32_t k = 0; k < s; ++k)
            if (names_.switches[k] == n) return std::to_string(s);
        return quote(n);
    }
    std::string value(T k, uint32_t v, uint8_t flags) const {
        switch (k) {
        case T::Player: return player(v);
        case T::Unit: return v < 233 ? quote(kTextUnitNames[v]) : std::to_string(v);
        case T::Location: return location(v);
        case T::Number:
        case T::Quantity: return std::to_string(v);
        case T::Switch: return switchName(v);
        case T::TextFlags: return flags & 4 ? "Always Display" : "Don't Always Display";
        case T::Text:
        case T::Sound: return v ? quote(strings_.get(v)) : std::string("\"\"");
        case T::NumUnits: return v ? std::to_string(v) : "All";
        case T::Script: {
            if (!v) return "No Script";
            std::string s;
            for (int b = 0; b < 4; ++b) {
                const char ch = char((v >> (8 * b)) & 0xFF);
                s += ch ? ch : ' ';
            }
            return quote(s);
        }
        case T::Memory: return hex8(kDeathTable + v * 4);
        case T::Mask: return hex8(v);
        default:
            for (const Word& w : words(k))
                if (w.v == v) return w.w;
            return std::to_string(v);
        }
    }

    const StringTable& strings_;
    const ClassicTextNames& names_;
};

// --- Reading -------------------------------------------------------------------------------------------------------

struct Tok {
    enum Kind { End, Word, Str, Punct } kind = End;
    std::string text;  // a word (its spaces as one), a string's bytes, or the character
    int line = 1;
};

class Lexer {
public:
    explicit Lexer(const std::string& s) : s_(s) {}
    Tok next() {
        skip();
        Tok t;
        t.line = line_;
        if (p_ >= s_.size()) return t;
        const char ch = s_[p_];
        if (ch == '"') {
            t.kind = Tok::Str;
            ++p_;
            while (p_ < s_.size() && s_[p_] != '"') {
                if (s_[p_] == '\n') ++line_;
                if (s_[p_] == '\\' && p_ + 1 < s_.size()) {
                    t.text += escape();
                    continue;
                }
                t.text += s_[p_++];
            }
            if (p_ >= s_.size()) {
                unterminated = true;
                return t;
            }
            ++p_;
            return t;
        }
        if (std::string("(){},;:").find(ch) != std::string::npos) {
            t.kind = Tok::Punct, t.text = std::string(1, ch);
            ++p_;
            return t;
        }
        t.kind = Tok::Word;
        bool space = false;
        while (p_ < s_.size()) {
            const char c = s_[p_];
            if (std::string("(){},;:\"\n").find(c) != std::string::npos || (c == '/' && p_ + 1 < s_.size() && s_[p_ + 1] == '/')) break;
            if (c == ' ' || c == '\t' || c == '\r') space = true;
            else {
                if (space && !t.text.empty()) t.text += ' ';
                space = false;
                t.text += c;
            }
            ++p_;
        }
        return t;
    }
    bool unterminated = false;

private:
    void skip() {
        while (p_ < s_.size()) {
            const char c = s_[p_];
            if (c == '\n') ++line_, ++p_;
            else if (std::isspace(static_cast<unsigned char>(c))) ++p_;
            else if (c == '/' && p_ + 1 < s_.size() && s_[p_ + 1] == '/') {
                while (p_ < s_.size() && s_[p_] != '\n') ++p_;
            } else break;
        }
    }
    static int hexDigit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
    // At a backslash: the character it makes (C escapes; \x with one or two hex digits; octal with up to three digits).
    std::string escape() {
        const char e = s_[p_ + 1];
        p_ += 2;
        switch (e) {
        case 'n': return "\n";
        case 'r': return "\r";
        case 't': return "\t";
        case 'a': return "\a";
        case 'b': return "\b";
        case 'f': return "\f";
        case 'v': return "\v";
        case 'x':
        case 'X': {
            int v = 0, n = 0;
            while (n < 2 && p_ < s_.size() && hexDigit(s_[p_]) >= 0) v = v * 16 + hexDigit(s_[p_++]), ++n;
            return n ? std::string(1, char(v)) : std::string(1, e);
        }
        default:
            if (e >= '0' && e <= '7') {
                int v = e - '0', n = 1;
                while (n < 3 && p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '7') v = v * 8 + (s_[p_++] - '0'), ++n;
                return std::string(1, char(v & 0xFF));
            }
            if (e == '\n') ++line_;
            return std::string(1, e);  // (\\, \", \', \? and the rest: the character)
        }
    }

    const std::string& s_;
    size_t p_ = 0;
    int line_ = 1;
};

struct Fail {
    int line;
    std::string message;
};

class Reader {
public:
    Reader(const std::string& text, StringTable& strings, const ClassicTextNames& names) : lex_(text), strings_(strings), names_(names) {}
    virtual ~Reader() = default;

    std::vector<ClassicTrigger> all() {
        std::vector<ClassicTrigger> out;
        advance();
        while (tok_.kind != Tok::End) out.push_back(trigger());
        return out;
    }

protected:
    [[noreturn]] void fail(const std::string& m, int line = 0) const { throw Fail{line ? line : tok_.line, m}; }
    virtual Tok lex() {
        Tok t = lex_.next();
        if (lex_.unterminated) fail("A text has no closing quote (\").", t.line);
        return t;
    }
    void advance() { tok_ = lex(); }
    bool isPunct(char c) const { return tok_.kind == Tok::Punct && tok_.text[0] == c; }
    void expect(char c, const char* where) {
        if (!isPunct(c)) fail(std::string("Expected \"") + c + "\" " + where + (tok_.kind == Tok::End ? ", but the text ends." : ", not " + shown() + "."));
        advance();
    }
    std::string shown() const {
        if (tok_.kind == Tok::Str) return "\"" + tok_.text + "\"";
        if (tok_.kind == Tok::End) return "the end of the text";
        return "\"" + tok_.text + "\"";
    }
    bool isWord(const char* n) const { return tok_.kind == Tok::Word && norm(tok_.text) == n; }

    virtual ClassicTrigger trigger() {
        if (isWord("BRIEFING")) fail("Briefing triggers are not read here: edit them on the Briefing page.");
        if (!isWord("TRIGGER")) fail("Expected a trigger (Trigger(...){ ... }), not " + shown() + ".");
        const int start = tok_.line;
        advance();
        if (isPunct('{')) fail("This is TrigEdit+ syntax: choose TrigEdit+ in the menu above the text.");
        expect('(', "after Trigger");
        ClassicTrigger t;
        t.conditions = {};
        t.actions = std::vector<ClassicAction>(size_t(kClassicActions));
        bool any = false;
        while (!isPunct(')')) {
            if (any) expect(',', "between the players");
            Tok v = arg();
            const uint32_t g = parsePlayer(v);
            if (g >= uint32_t(kClassicGroups)) fail("A trigger cannot be for player " + std::to_string(g) + ".", v.line);
            uint32_t n = 1;
            if (isPunct(':')) {
                advance();
                n = number(arg());
                if (n > 255) fail("The value after \":\" is at most 255.");
            }
            t.players[g] = uint8_t(n);
            any = true;
        }
        advance();
        expect('{', "after the players");
        if (!isWord("CONDITIONS")) fail("Expected \"Conditions:\", not " + shown() + ".");
        advance();
        expect(':', "after Conditions");
        int nc = 0;
        while (!(isWord("ACTIONS"))) {
            if (tok_.kind == Tok::End) fail("The trigger that starts on line " + std::to_string(start) + " has no \"Actions:\".");
            ClassicCondition c = condition();
            if (nc >= kClassicConditions) fail("A trigger has at most 16 conditions.", entryLine_);
            t.conditions[size_t(nc++)] = c;
        }
        advance();
        expect(':', "after Actions");
        int na = 0;
        while (!isPunct('}') && !isWord("FLAGS")) {
            if (tok_.kind == Tok::End) fail("The trigger that starts on line " + std::to_string(start) + " has no closing \"}\".");
            ClassicAction a = action();
            if (na >= kClassicActions) fail("A trigger has at most 64 actions.", entryLine_);
            t.actions[size_t(na++)] = a;
        }
        if (isWord("FLAGS")) {
            advance();
            expect(':', "after Flags");
            if (tok_.kind != Tok::Word) fail("Expected the trigger's flags (32 binary digits), not " + shown() + ".");
            uint32_t f = 0;
            const std::string bits = norm(tok_.text);
            if (bits.empty() || bits.size() > 32 || bits.find_first_not_of("01") != std::string::npos)
                fail("The trigger's flags are 32 binary digits (0 and 1).");
            for (char b : bits) f = (f << 1) | uint32_t(b == '1');
            t.flags = f;
            advance();
            if (isPunct(';')) advance();
        }
        expect('}', "at the end of the trigger");
        return t;
    }

    // One condition or action: [;] Name(values);  `disabled`: the ";" before it.
    std::string entryHead(bool& disabled, std::vector<Tok>& values) {
        disabled = false;
        if (isPunct(';')) disabled = true, advance();
        entryLine_ = tok_.line;
        if (tok_.kind != Tok::Word) fail("Expected a condition or an action, not " + shown() + ".");
        const std::string name = tok_.text;
        advance();
        expect('(', ("after " + name).c_str());
        while (!isPunct(')')) {
            if (!values.empty()) expect(',', "between the values");
            values.push_back(arg());
        }
        const int close = tok_.line;
        advance();
        if (isPunct(';') && tok_.line == close) advance();  // (a ";" on the next line turns off the next one)
        return name;
    }
    Tok arg() {
        if (tok_.kind != Tok::Word && tok_.kind != Tok::Str) fail("Expected a value, not " + shown() + ".");
        Tok t = tok_;
        advance();
        return t;
    }

    ClassicCondition condition() {
        bool off = false;
        std::vector<Tok> v;
        const std::string name = entryHead(off, v), n = norm(name);
        ClassicCondition c;
        const std::vector<Arg>* args = nullptr;
        if (n == "MEMORY" || n == "MEMORYMASKED" || n == "MASKEDMEMORY" || n == "MASKEDMEMORYADDR") {
            const bool masked = n != "MEMORY";
            c = makeClassicCondition(15);
            c.unit = 0;
            if (masked) c.internal = kMask;
            args = masked ? &kMemoryCondMasked : &kMemoryCond;
        } else if (n == "CUSTOM") {
            args = &kCustomCond;
        } else {
            int type = -1;
            for (size_t i = 0; i < conditionDefs().size(); ++i)
                if (*conditionDefs()[i].name && norm(conditionDefs()[i].name) == n) type = int(i);
            if (n == "COMMANDTHEMOSTAT") type = 7;
            if (type < 0) fail("There is no condition \"" + name + "\".", entryLine_);
            c = makeClassicCondition(uint8_t(type));
            args = &conditionDefs()[size_t(type)].args;
        }
        if (v.size() != args->size())
            fail(name + " has " + std::to_string(args->size()) + (args->size() == 1 ? " value" : " values") + ", not " + std::to_string(v.size()) + ".", entryLine_);
        for (size_t k = 0; k < args->size(); ++k) {
            uint8_t flags = c.flags;
            setField(c, (*args)[k].field, parse((*args)[k].kind, v[k], flags));
            if ((*args)[k].field != F::Flags) c.flags = flags;
        }
        if (n != "CUSTOM") c.flags = uint8_t(off ? (c.flags | 2) : (c.flags & ~2u));
        else if (off) c.flags |= 2;
        return c;
    }

    ClassicAction action() {
        bool off = false;
        std::vector<Tok> v;
        const std::string name = entryHead(off, v), n = norm(name);
        ClassicAction a;
        const std::vector<Arg>* args = nullptr;
        if (n == "SETMEMORY" || n == "SETMEMORYMASKED" || n == "MASKEDMEMORYADDR" || n == "SETMASKEDMEMORY") {
            const bool masked = n != "SETMEMORY";
            a = makeClassicAction(45);
            a.unit = 0;
            if (masked) a.internal = kMask;
            args = masked ? &kMemoryActMasked : &kMemoryAct;
        } else if (n == "CUSTOM") {
            args = &kCustomAct;
        } else {
            int type = -1;
            for (size_t i = 0; i < actionDefs().size(); ++i)
                if (*actionDefs()[i].name && norm(actionDefs()[i].name) == n) type = int(i);
            if (n == "MODIFYUNITHANGARCOUNT") type = 53;
            if (n == "PLAYSOUND") type = 8;
            if (type < 0) fail("There is no action \"" + name + "\".", entryLine_);
            a = makeClassicAction(uint8_t(type));
            args = &actionDefs()[size_t(type)].args;
        }
        if (v.size() != args->size())
            fail(name + " has " + std::to_string(args->size()) + (args->size() == 1 ? " value" : " values") + ", not " + std::to_string(v.size()) + ".", entryLine_);
        for (size_t k = 0; k < args->size(); ++k) {
            uint8_t flags = a.flags;
            const uint32_t val = parse((*args)[k].kind, v[k], flags);
            if ((*args)[k].kind == T::TextFlags) a.flags = flags;
            else setField(a, (*args)[k].field, val);
        }
        if (n != "CUSTOM") a.flags = uint8_t(off ? (a.flags | 2) : (a.flags & ~2u));
        else if (off) a.flags |= 2;
        return a;
    }

    // --- Values ---

    std::optional<uint32_t> tryNumber(const Tok& t) const {
        if (t.kind != Tok::Word) return std::nullopt;
        const std::string s = norm(t.text);
        if (s.empty()) return std::nullopt;
        unsigned long long v = 0;
        size_t i = 0;
        int base = 10;
        if (s.size() > 2 && s[0] == '0' && s[1] == 'X') base = 16, i = 2;
        for (; i < s.size(); ++i) {
            const char c = s[i];
            int d = c >= '0' && c <= '9' ? c - '0' : base == 16 && c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return std::nullopt;
            v = v * unsigned(base) + unsigned(d);
            if (v > 0xFFFFFFFFull) return std::nullopt;
        }
        return uint32_t(v);
    }
    uint32_t number(const Tok& t) const {
        if (auto v = tryNumber(t)) return *v;
        fail("Expected a number, not " + (t.kind == Tok::Str ? "\"" + t.text + "\"" : t.text) + ".", t.line);
    }

    uint32_t parsePlayer(const Tok& t) const {
        if (t.kind == Tok::Word)
            if (auto v = tryNumber(t)) return *v;
        const std::string n = norm(t.text);
        for (uint32_t g = 0; g < 27; ++g)
            if (norm(kGroupNames[g]) == n) return g;
        for (size_t f = 0; f < names_.forces.size() && f < 4; ++f)
            if (!names_.forces[f].empty() && (names_.forces[f] == t.text || norm(names_.forces[f]) == n)) return uint32_t(18 + f);
        if (n.size() > 1 && n[0] == 'P' && n.find_first_not_of("0123456789", 1) == std::string::npos) {  // P1-P12
            const int k = std::atoi(n.c_str() + 1);
            if (k >= 1 && k <= 12) return uint32_t(k - 1);
        }
        if (n == "ALLPLAYER" || n == "ALLPLAYERS") return 17;
        fail("There is no player \"" + t.text + "\".", t.line);
    }
    uint32_t parseUnit(const Tok& t) const {
        if (t.kind == Tok::Word)
            if (auto v = tryNumber(t)) return *v;
        const std::string n = norm(t.text);
        for (uint32_t u = 0; u < 233; ++u)
            if (norm(kTextUnitNames[u]) == n) return u;
        for (const TextUnitAlias& a : kTextUnitAliases)
            if (norm(a.name) == n) return a.unit;
        for (size_t u = 0; u < names_.units.size(); ++u)
            if (!names_.units[u].empty() && norm(names_.units[u]) == n) return uint32_t(u);
        fail("There is no unit \"" + t.text + "\".", t.line);
    }
    uint32_t parseLocation(const Tok& t) const {
        if (t.kind == Tok::Word) {
            if (auto v = tryNumber(t)) return *v;
            if (norm(t.text) == "NOLOCATION") return 0;
        }
        for (size_t l = 1; l < names_.locations.size(); ++l)  // (the same name: the first location)
            if (!names_.locations[l].empty() && names_.locations[l] == t.text) return uint32_t(l);
        const std::string n = norm(t.text);
        for (size_t l = 1; l < names_.locations.size(); ++l)
            if (!names_.locations[l].empty() && norm(names_.locations[l]) == n) return uint32_t(l);
        if (n == "ANYWHERE") return kAnywhere;
        fail("There is no location \"" + t.text + "\".", t.line);
    }
    uint32_t parseSwitch(const Tok& t) const {
        if (t.kind == Tok::Word)
            if (auto v = tryNumber(t)) return *v;  // (0-based, as SCMDraft reads it)
        for (size_t s = 0; s < names_.switches.size(); ++s)
            if (!names_.switches[s].empty() && names_.switches[s] == t.text) return uint32_t(s);
        const std::string n = norm(t.text);
        if (n.size() > 6 && n.compare(0, 6, "SWITCH") == 0 && n.find_first_not_of("0123456789", 6) == std::string::npos) {
            const int k = std::atoi(n.c_str() + 6);
            if (k >= 1 && k <= 256) return uint32_t(k - 1);
        }
        for (size_t s = 0; s < names_.switches.size(); ++s)
            if (!names_.switches[s].empty() && norm(names_.switches[s]) == n) return uint32_t(s);
        fail("There is no switch \"" + t.text + "\".", t.line);
    }
    uint32_t parseScript(const Tok& t) const {
        const std::string n = norm(t.text);
        if (t.kind == Tok::Word && (n == "NOSCRIPT" || n == "0")) return 0;
        if (t.kind == Tok::Str && t.text.size() == 4) {
            uint32_t v = 0;
            for (int b = 3; b >= 0; --b) v = (v << 8) | static_cast<unsigned char>(t.text[size_t(b)] == ' ' ? 0 : t.text[size_t(b)]);
            // (a script whose id has spaces: the spaces as they are, when the game has it)
            uint32_t raw = 0;
            for (int b = 3; b >= 0; --b) raw = (raw << 8) | static_cast<unsigned char>(t.text[size_t(b)]);
            for (const ClassicAiScript& s : names_.ai)
                if (s.id == raw) return raw;
            return v;
        }
        for (const ClassicAiScript& s : names_.ai)
            if (norm(s.name) == n) return s.id;
        if (t.kind == Tok::Word)
            if (auto v = tryNumber(t)) return *v;
        fail("There is no AI script \"" + t.text + "\".", t.line);
    }
    uint32_t text(const Tok& t, bool sound) const {
        if (t.kind == Tok::Word) {
            const std::string n = norm(t.text);
            if (n == "NOSTRING" || n == "NOSOUND" || n == "NOWAV" || n == "0") return 0;
            fail(std::string("Expected a ") + (sound ? "sound file" : "text") + " in quotes (\"...\"), not " + t.text + ".", t.line);
        }
        return t.text.empty() ? 0 : classicStringId(strings_, t.text);
    }

    uint32_t parse(T k, const Tok& t, uint8_t& flags) const {
        switch (k) {
        case T::Player: return parsePlayer(t);
        case T::Unit: return parseUnit(t);
        case T::Location: return parseLocation(t);
        case T::Number: return number(t);
        case T::Switch: return parseSwitch(t);
        case T::Text: return text(t, false);
        case T::Sound: return text(t, true);
        case T::Script: return parseScript(t);
        case T::NumUnits:
        case T::Quantity:
            if (norm(t.text) == "ALL") return 0;
            return number(t);
        case T::TextFlags: {
            const std::string n = norm(t.text);
            if (n == "ALWAYSDISPLAY") flags |= 4;
            else if (n == "DON'TALWAYSDISPLAY" || n == "DONTALWAYSDISPLAY") flags = uint8_t(flags & ~4u);
            else if (auto v = tryNumber(t)) flags = uint8_t(*v);
            else fail("Expected Always Display or Don't Always Display, not " + t.text + ".", t.line);
            return 0;
        }
        case T::Memory: {
            const uint32_t a = number(t);
            if ((a - kDeathTable) % 4) fail("A memory address must be a multiple of 4 from 0x0058A364.", t.line);
            return uint32_t(int32_t(a - kDeathTable) / 4);
        }
        case T::Mask: return number(t);
        default: {
            const std::string n = norm(t.text);
            for (const Word& w : words(k))
                if (norm(w.w) == n) return w.v;
            for (const Alias& a : kAliases)
                if (a.kind == k && n == a.w) return a.v;
            if (auto v = tryNumber(t)) return *v;
            std::string list;
            for (const Word& w : words(k)) list += (list.empty() ? "" : ", ") + std::string(w.w);
            fail("Expected one of " + list + ", not " + t.text + ".", t.line);
        }
        }
    }

    Lexer lex_;
    Tok tok_;
    int entryLine_ = 0;
    StringTable& strings_;
    const ClassicTextNames& names_;
};

#include "classic_text_plus.inc"

std::unique_ptr<Writer> makeWriter(const StringTable& strings, const ClassicTextNames& names) {
    if (names.syntax == ClassicTextSyntax::TrigEditPlus) return std::make_unique<PlusWriter>(strings, names);
    return std::make_unique<Writer>(strings, names);
}
}  // namespace

std::string classicTriggersToText(const std::vector<ClassicTrigger>& triggers, const StringTable& strings, const ClassicTextNames& names) {
    const std::unique_ptr<Writer> w = makeWriter(strings, names);
    std::string out;
    for (const ClassicTrigger& t : triggers) out += w->trigger(t);
    return out;
}

namespace {
// The pairs of two lists of texts: the same first and last items (in order), then in the middle each text with the
// first unpaired one of the same text in the other list (in order: the same lines with other hidden bytes, a batch's
// markers, keep their order). `same[i]`: the item of `b` for `a[i]`, or -1; `left` (optional): the middle's items of `a`
// and `b` that have no pair, in order.
void pairTexts(const std::vector<std::string>& a, const std::vector<std::string>& b, std::vector<long>& same,
               std::vector<std::pair<long, long>>* left = nullptr) {
    same.assign(a.size(), -1);
    size_t head = 0;
    while (head < a.size() && head < b.size() && a[head] == b[head]) same[head] = long(head), ++head;
    size_t tail = 0;
    while (tail < a.size() - head && tail < b.size() - head && a[a.size() - 1 - tail] == b[b.size() - 1 - tail])
        same[a.size() - 1 - tail] = long(b.size() - 1 - tail), ++tail;
    std::map<std::string, std::vector<size_t>> free;
    for (size_t j = b.size() - tail; j-- > head;) free[b[j]].push_back(j);  // (reversed: back() is the first)
    std::vector<bool> used(b.size(), false);
    for (size_t i = head; i < a.size() - tail; ++i) {
        auto it = free.find(a[i]);
        if (it == free.end() || it->second.empty()) continue;
        same[i] = long(it->second.back());
        used[it->second.back()] = true;
        it->second.pop_back();
    }
    if (!left) return;
    std::vector<long> ra, rb;
    for (size_t i = head; i < a.size() - tail; ++i)
        if (same[i] < 0) ra.push_back(long(i));
    for (size_t j = head; j < b.size() - tail; ++j)
        if (!used[j]) rb.push_back(long(j));
    for (size_t k = 0; k < ra.size() && k < rb.size(); ++k) left->push_back({ra[k], rb[k]});
}

// The entries of one trigger's array that have a type, with their lines.
template <class List>
void entryLines(const Writer& w, const List& es, std::vector<size_t>& at, std::vector<std::string>& lines) {
    for (size_t k = 0; k < es.size(); ++k)
        if (es[k].type) at.push_back(k), lines.push_back(w.line(es[k]));
}

template <class List>
void keepEntries(const Writer& w, const Writer& wb, List& now, const List& old) {
    std::vector<size_t> at, oldAt;
    std::vector<std::string> lines, oldLines;
    entryLines(w, now, at, lines);
    entryLines(wb, old, oldAt, oldLines);
    std::vector<long> same;
    pairTexts(lines, oldLines, same);
    for (size_t i = 0; i < same.size(); ++i)
        if (same[i] >= 0) now[at[i]] = old[oldAt[size_t(same[i])]];
}
}  // namespace

void classicKeepUnchanged(std::vector<ClassicTrigger>& read, const std::vector<ClassicTrigger>& before, const StringTable& strings,
                          const ClassicTextNames& names, const UnitPropSlots* propsBefore) {
    ClassicTextNames namesBefore = names;
    if (propsBefore) namesBefore.props = *propsBefore;
    const std::unique_ptr<Writer> writer = makeWriter(strings, names), writerBefore = makeWriter(strings, namesBefore);
    const Writer &w = *writer, &wb = *writerBefore;
    const std::vector<ClassicTrigger> asRead = propsBefore ? read : std::vector<ClassicTrigger>();
    std::vector<std::string> now, old;
    for (const ClassicTrigger& t : read) now.push_back(w.trigger(t));
    for (const ClassicTrigger& t : before) old.push_back(wb.trigger(t));
    std::vector<long> same;
    std::vector<std::pair<long, long>> changed;  // (a changed trigger: the one at its place in the old list)
    pairTexts(now, old, same, &changed);
    for (size_t i = 0; i < same.size(); ++i)
        if (same[i] >= 0) read[i] = before[size_t(same[i])];
    for (const auto& [i, o] : changed) {
        keepEntries(w, wb, read[size_t(i)].conditions, before[size_t(o)].conditions);
        keepEntries(w, wb, read[size_t(i)].actions, before[size_t(o)].actions);
        if (names.syntax != ClassicTextSyntax::TrigEditPlus) continue;
        // (what its heading does not show: a player's value other than 1, the game's own flags)
        ClassicTrigger& t = read[size_t(i)];
        const ClassicTrigger& was = before[size_t(o)];
        for (size_t g = 0; g < t.players.size(); ++g)
            if (t.players[g] && was.players[g]) t.players[g] = was.players[g];
        t.flags |= was.flags & ~kPlusFlagBits;
    }
    // A set of unit properties that has new values now: no old action brings its number back.
    if (!propsBefore || propsBefore->slots.empty() || propsBefore->slots.size() != names.props.slots.size()) return;
    for (size_t i = 0; i < read.size(); ++i)
        for (size_t k = 0; k < read[i].actions.size() && k < asRead[i].actions.size(); ++k) {
            ClassicAction& a = read[i].actions[k];
            if (a.type != 11 || asRead[i].actions[k].type != 11 || !isPropSet(a.number)) continue;
            const std::ptrdiff_t at = std::ptrdiff_t(a.number - 1) * UnitPropSlots::kSize;
            if (!std::equal(propsBefore->slots.begin() + at, propsBefore->slots.begin() + at + UnitPropSlots::kSize, names.props.slots.begin() + at))
                a.number = asRead[i].actions[k].number;
        }
}

bool classicTriggersFromText(const std::string& text, StringTable& strings, const ClassicTextNames& names,
                             std::vector<ClassicTrigger>& out, ClassicTextError& error, UnitPropSlots* props) {
    StringTable trial = strings;
    try {
        if (names.syntax == ClassicTextSyntax::TrigEditPlus) {
            PlusReader r(text, trial, names);
            out = r.all();
            r.finish(out);
            if (props) *props = std::move(r.props);
        } else {
            out = Reader(text, trial, names).all();
            if (props) *props = names.props;
        }
    } catch (const Fail& f) {
        error.line = f.line, error.message = f.message;
        return false;
    }
    strings = std::move(trial);
    error = {};
    return true;
}

std::optional<ClassicTextSyntax> classicTextSyntaxOf(const std::string& text) {
    for (size_t p = 0; p < text.size();) {
        const std::string two = text.substr(p, 2);
        if (std::isspace(static_cast<unsigned char>(text[p]))) {
            ++p;
        } else if (two == "//" || two == "--") {
            if (text.compare(p, 4, "--[[") == 0) p = std::min(text.size(), text.find("]]", p));
            p = std::min(text.size(), text.find('\n', p));
        } else {
            if (norm(text.substr(p, 7)) != "TRIGGER") return std::nullopt;
            const size_t a = text.find_first_not_of(" \t\r\n", p + 7), b = a == std::string::npos ? a : text.find_first_not_of(" \t\r\n", a + 1);
            if (a == std::string::npos) return std::nullopt;
            const bool plus = text[a] == '{' || (text[a] == '(' && b != std::string::npos && text[b] == '{');
            return plus ? ClassicTextSyntax::TrigEditPlus : ClassicTextSyntax::TrigEdit;
        }
    }
    return std::nullopt;
}

}  // namespace stardraft
