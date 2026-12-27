// The TrigEdit+ syntax of the classic triggers as text (included by classic_text.cpp, in its unnamed namespace): what
// TrigEditPlus writes, a list of tables in the Lua form. Only that form is read: Lua code (loops, variables, functions)
// is an error. More values than TrigEditPlus writes come last in the brackets, where it ignores them.

// Create unit with properties has the number of a set of unit properties; the text has the set itself ({hitpoint = 50}).
struct PlusDef {
    const char* name;  // "": the raw form, Condition(...) or Action(...)
    std::vector<Arg> args;
    size_t least = 99;  // the values after this many can be left out (Always display: on; a time: 0)
};

// The conditions by type.
const std::vector<PlusDef>& plusConditions() {
    static const Arg res{T::Resource, F::Resource}, score{T::Score, F::Resource};
    static const std::vector<PlusDef> d = {
        {"", {}},
        {"CountdownTimer", {kCmp, kAmount}},
        {"Command", {kPlayer, kCmp, kAmount, kUnit}},
        {"Bring", {kPlayer, kCmp, kAmount, kUnit, kLoc}},
        {"Accumulate", {kPlayer, kCmp, kAmount, res}},
        {"Kills", {kPlayer, kCmp, kAmount, kUnit}},
        {"CommandMost", {kUnit}},
        {"CommandMostAt", {kUnit, kLoc}},
        {"MostKills", {kUnit}},
        {"HighestScore", {score}},
        {"MostResources", {res}},
        {"Switch", {{T::Switch, F::Resource}, {T::SwitchState, F::Comparison}}},
        {"ElapsedTime", {kCmp, kAmount}},
        {"Briefing", {}},
        {"Opponents", {kPlayer, kCmp, kAmount}},
        {"Deaths", {kPlayer, kCmp, kAmount, kUnit}},
        {"CommandLeast", {kUnit}},
        {"CommandLeastAt", {kUnit, kLoc}},
        {"LeastKills", {kUnit}},
        {"LowestScore", {score}},
        {"LeastResources", {res}},
        {"Score", {kPlayer, score, kCmp, kAmount}},
        {"Always", {}},
        {"Never", {}},
    };
    return d;
}
const PlusDef kPlusMemory{"Memory", {{T::Memory, F::Player}, kCmp, {T::Mask, F::Amount}}};
const PlusDef kPlusMemoryX{"MemoryX", {{T::Memory, F::Player}, kCmp, {T::Mask, F::Amount}, {T::Mask, F::Location}}};
const PlusDef kPlusDeathsX{"DeathsX", {kPlayer, kCmp, kAmount, kUnit, {T::Mask, F::Location}}};
const PlusDef kPlusCondition{"Condition",
                             {{T::Number, F::Location}, {T::Number, F::Player}, kAmount, {T::Number, F::Unit}, {T::Number, F::Comparison},
                              {T::Number, F::Type}, {T::Number, F::Resource}, {T::Number, F::Flags}, {T::Number, F::Internal}},
                             8};

// The actions by type.
const std::vector<PlusDef>& plusActions() {
    static const Arg text{T::Text, F::Text}, wav{T::Sound, F::Wav}, time{T::Number, F::Time}, num{T::Number, F::Number},
        always{T::TextFlags, F::Flags}, mod{T::Modifier, F::Modifier}, qty{T::Quantity, F::Modifier}, count{T::NumUnits, F::Modifier},
        state{T::StateMod, F::Modifier}, res{T::Resource, F::Unit}, score{T::Score, F::Unit}, loc2{T::Location, F::Number},
        player2{T::Player, F::Number}, script{T::Script, F::Number};
    static const std::vector<PlusDef> d = {
        {"", {}},
        {"Victory", {}},
        {"Defeat", {}},
        {"PreserveTrigger", {}},
        {"Wait", {time}},
        {"PauseGame", {}},
        {"UnpauseGame", {}},
        {"Transmission", {kUnit, kLoc, wav, mod, num, text, always, time}, 6},
        {"PlayWAV", {wav, time}, 1},
        {"DisplayText", {text, always}, 1},
        {"CenterView", {kLoc}},
        {"CreateUnitWithProperties", {count, kUnit, kLoc, kPlayer, {T::Props, F::Number}}},
        {"SetMissionObjectives", {text}},
        {"SetSwitch", {{T::Switch, F::Number}, {T::SwitchMod, F::Modifier}}},
        {"SetCountdownTimer", {mod, time}},
        {"RunAIScript", {script}},
        {"RunAIScriptAt", {script, kLoc}},
        {"LeaderBoardControl", {kUnit, text}},
        {"LeaderBoardControlAt", {kUnit, kLoc, text}},
        {"LeaderBoardResources", {res, text}},
        {"LeaderBoardKills", {kUnit, text}},
        {"LeaderBoardScore", {score, text}},
        {"KillUnit", {kUnit, kPlayer}},
        {"KillUnitAt", {count, kUnit, kLoc, kPlayer}},
        {"RemoveUnit", {kUnit, kPlayer}},
        {"RemoveUnitAt", {count, kUnit, kLoc, kPlayer}},
        {"SetResources", {kPlayer, mod, num, res}},
        {"SetScore", {kPlayer, mod, num, score}},
        {"MinimapPing", {kLoc}},
        {"TalkingPortrait", {kUnit, time}},
        {"MuteUnitSpeech", {}},
        {"UnMuteUnitSpeech", {}},
        {"LeaderBoardComputerPlayers", {state}},
        {"LeaderBoardGoalControl", {num, kUnit, text}},
        {"LeaderBoardGoalControlAt", {num, kUnit, kLoc, text}},
        {"LeaderBoardGoalResources", {num, res, text}},
        {"LeaderBoardGoalKills", {num, kUnit, text}},
        {"LeaderBoardGoalScore", {num, score, text}},
        {"MoveLocation", {loc2, kUnit, kPlayer, kLoc}},
        {"MoveUnit", {count, kUnit, kPlayer, kLoc, loc2}},
        {"LeaderBoardGreed", {num}},
        {"SetNextScenario", {text}},
        {"SetDoodadState", {state, kUnit, kPlayer, kLoc}},
        {"SetInvincibility", {state, kUnit, kPlayer, kLoc}},
        {"CreateUnit", {qty, kUnit, kLoc, kPlayer}},
        {"SetDeaths", {kPlayer, mod, num, kUnit}},
        {"Order", {kUnit, kPlayer, kLoc, {T::Order, F::Modifier}, loc2}},
        {"Comment", {text}},
        {"GiveUnits", {count, kUnit, kPlayer, kLoc, player2}},
        {"ModifyUnitHitPoints", {count, kUnit, kPlayer, kLoc, num}},
        {"ModifyUnitEnergy", {count, kUnit, kPlayer, kLoc, num}},
        {"ModifyUnitShields", {count, kUnit, kPlayer, kLoc, num}},
        {"ModifyUnitResourceAmount", {count, kPlayer, kLoc, num}},
        {"ModifyUnitHangarCount", {num, count, kUnit, kPlayer, kLoc}},
        {"PauseTimer", {}},
        {"UnpauseTimer", {}},
        {"Draw", {}},
        {"SetAllianceStatus", {kPlayer, {T::Alliance, F::Unit}}},
    };
    return d;
}
const PlusDef kPlusSetMemory{"SetMemory", {{T::Memory, F::Player}, {T::Modifier, F::Modifier}, {T::Mask, F::Number}}};
const PlusDef kPlusSetMemoryX{"SetMemoryX", {{T::Memory, F::Player}, {T::Modifier, F::Modifier}, {T::Mask, F::Number}, {T::Mask, F::Location}}};
const PlusDef kPlusSetDeathsX{"SetDeathsX", {kPlayer, {T::Modifier, F::Modifier}, {T::Number, F::Number}, kUnit, {T::Mask, F::Location}}};
const PlusDef kPlusAction{"Action",
                          {{T::Number, F::Location}, {T::Number, F::Text}, {T::Number, F::Wav}, {T::Number, F::Time}, {T::Number, F::Player},
                           {T::Number, F::Number}, {T::Number, F::Unit}, {T::Number, F::Type}, {T::Number, F::Modifier}, {T::Number, F::Flags},
                           {T::Number, F::Internal}},
                          10};

const char* const kPlusGroups[27] = {"P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8", "P9", "P10", "P11", "P12", "",
                                     "CurrentPlayer", "Foes", "Allies", "NeutralPlayers", "AllPlayers", "Force1", "Force2",
                                     "Force3", "Force4", "", "", "", "", "NonAlliedVictoryPlayers"};

const std::vector<Word>& plusWords(T k) {
    static const std::vector<Word> cmp{{0, "AtLeast"}, {1, "AtMost"}, {10, "Exactly"}}, res{{0, "Ore"}, {1, "Gas"}, {2, "OreAndGas"}},
        score{{0, "Total"}, {1, "Units"}, {2, "Buildings"}, {3, "UnitsAndBuildings"}, {4, "Kills"}, {5, "Razings"}, {6, "KillsAndRazings"}, {7, "Custom"}},
        swState{{2, "Set"}, {3, "Cleared"}}, mod{{7, "SetTo"}, {8, "Add"}, {9, "Subtract"}},
        swMod{{4, "Set"}, {5, "Clear"}, {6, "Toggle"}, {11, "Random"}}, stMod{{4, "Enable"}, {5, "Disable"}, {6, "Toggle"}},
        order{{0, "Move"}, {1, "Patrol"}, {2, "Attack"}}, ally{{0, "Enemy"}, {1, "Ally"}, {2, "AlliedVictory"}};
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
    default: return words(k);
    }
}

// The trigger's flags that have a word; the game's own bits have none (classicKeepUnchanged keeps them).
const Word kPlusFlags[] = {{1, "actexec"}, {4, "preserved"}, {8, "disabled"}};
constexpr uint32_t kPlusFlagBits = 1 | 4 | 8;

// The unit properties, as TrigEditPlus names them: a state (its bit in the slot's u16 0 "counts" and u16 14 "is on"), or a
// value (its bit in the u16 2 "counts", where it is and how many bytes). classic_triggers.cpp has the slot's layout.
struct PlusProp {
    const char* name;
    bool state;
    int bit, at, bytes;
};
const PlusProp kPlusProps[] = {{"clocked", true, 0, 0, 0},      {"burrowed", true, 1, 0, 0},  {"intransit", true, 2, 0, 0},
                               {"hallucinated", true, 3, 0, 0}, {"invincible", true, 4, 0, 0}, {"hitpoint", false, 1, 5, 1},
                               {"shield", false, 2, 6, 1},      {"energy", false, 3, 7, 1},   {"resource", false, 4, 8, 4},
                               {"hanger", false, 5, 12, 2}};

// The table of set `n` (1 to 64), with every value that counts, also one that is the default.
std::string plusPropsText(const UnitPropSlots& props, uint32_t n) {
    const uint8_t* b = &props.slots[size_t(n - 1) * size_t(UnitPropSlots::kSize)];
    std::string o;
    for (const PlusProp& p : kPlusProps) {
        if (!(b[p.state ? 0 : 2] & (1 << p.bit))) continue;
        uint32_t v = 0;
        for (int k = 0; k < p.bytes; ++k) v |= uint32_t(b[p.at + k]) << (8 * k);
        o += std::string("\t\t\t") + p.name + " = " + (p.state ? (b[14] & (1 << p.bit) ? "true" : "false") : std::to_string(v)) + ",\n";
    }
    return o.empty() ? "{}" : "{\n" + o + "\t\t}";
}
bool isPropSet(uint32_t n) { return n >= 1 && n <= uint32_t(UnitPropSlots::kCount); }

// A Deaths condition or Set Deaths action on an address: the number of the death count from the table's start, when the
// text can say it as Memory (it reads back as that player number of unit type 0). A unit of 228 to 232 (Any unit, Men)
// is no address.
std::optional<uint32_t> plusAddress(uint32_t player, uint32_t unit) {
    if (unit >= 228 && unit < 233) return std::nullopt;
    if (player < 28 && (unit < 228 || player >= 12)) return std::nullopt;
    const uint32_t at = player + 12 * unit;
    return at < 28 ? std::nullopt : std::optional<uint32_t>(at);
}

class PlusWriter final : public Writer {
public:
    using Writer::Writer;

    std::string trigger(const ClassicTrigger& t) const override {
        std::string o = "Trigger {";
        if (const std::string c = comment(t); !c.empty()) o += " -- " + c;
        o += "\n\tplayers = {";
        bool first = true;
        for (uint32_t g = 0; g < uint32_t(kClassicGroups); ++g)
            if (t.players[g]) o += (first ? "" : ", ") + group(g), first = false;
        o += "},\n";
        std::string list;
        for (int i = 0; i < kClassicConditions && t.conditions[size_t(i)].type; ++i) list += line(t.conditions[size_t(i)]) + "\n";
        if (!list.empty()) o += "\tconditions = {\n" + list + "\t},\n";
        list.clear();
        for (int i = 0; i < int(t.actions.size()) && i < kClassicActions && t.actions[size_t(i)].type; ++i) list += line(t.actions[size_t(i)]) + "\n";
        if (!list.empty()) o += "\tactions = {\n" + list + "\t},\n";
        list.clear();
        for (const Word& f : kPlusFlags)
            if (t.flags & f.v) list += (list.empty() ? "" : ", ") + std::string(f.w);
        if (!list.empty()) o += "\tflag = {" + list + "},\n";
        if (t.currentAction) o += "\tstarting_action = " + std::to_string(t.currentAction) + ",\n";
        return o + "}\n\n";
    }
    std::string line(const ClassicCondition& c) const override {
        const bool masked = c.internal == kMask;
        const std::optional<uint32_t> at = c.type == 15 ? plusAddress(c.player, c.unit) : std::nullopt;
        const PlusDef& d = at ? (masked ? kPlusMemoryX : kPlusMemory)
                         : masked ? (c.type == 15 ? kPlusDeathsX : kPlusCondition)
                         : c.type < plusConditions().size() ? plusConditions()[c.type] : kPlusCondition;
        return entry(d, c, at);
    }
    std::string line(const ClassicAction& a) const override {
        const bool masked = a.internal == kMask;
        const std::optional<uint32_t> at = a.type == 45 ? plusAddress(a.player, a.unit) : std::nullopt;
        const PlusDef& d = at ? (masked ? kPlusSetMemoryX : kPlusSetMemory)
                         : masked ? (a.type == 45 ? kPlusSetDeathsX : kPlusAction)
                         : a.type < plusActions().size() ? plusActions()[a.type] : kPlusAction;
        return entry(d, a, at);
    }

private:
    template <class E>
    std::string entry(const PlusDef& d, const E& e, std::optional<uint32_t> at) const {
        size_t n = d.args.size();
        while (n > d.least && (d.args[n - 1].kind == T::TextFlags ? (e.flags & 4) != 0 : getField(e, d.args[n - 1].field) == 0)) --n;
        std::string o = std::string("\t\t") + (e.flags & 2 ? "Disabled(" : "") + d.name + "(";
        for (size_t k = 0; k < n; ++k)
            o += (k ? ", " : "") + plusValue(d.args[k].kind, at && d.args[k].kind == T::Memory ? *at : getField(e, d.args[k].field), e.flags);
        return o + (e.flags & 2 ? "));" : ");");
    }
    // The first line of the trigger's first comment, as TrigEditPlus puts it after the heading.
    std::string comment(const ClassicTrigger& t) const {
        for (const ClassicAction& a : t.actions) {
            if (!a.type) break;
            if (a.type != 47 || !a.text) continue;
            std::string s = strings_.get(a.text);
            s = quote(s.substr(0, s.find_first_of("\r\n")));
            return s.substr(1, s.size() - 2);
        }
        return {};
    }
    static std::string group(uint32_t g) { return g < 27 && *kPlusGroups[g] ? kPlusGroups[g] : std::to_string(g); }
    std::string plusValue(T k, uint32_t v, uint8_t flags) const {
        switch (k) {
        case T::Player: return group(v);
        case T::Location: return v ? value(k, v, flags) : "0";
        case T::Switch: {  // (its default name has a space here)
            const std::string s = value(k, v, flags), d = "Switch " + std::to_string(v + 1);
            if (s != "\"Switch" + std::to_string(v + 1) + "\"" || (v < names_.switches.size() && !names_.switches[v].empty())) return s;
            for (const std::string& o : names_.switches)
                if (o == d) return std::to_string(v);
            return "\"" + d + "\"";
        }
        case T::TextFlags: return flags & 4 ? "4" : "0";
        case T::Script:
            for (const TextAiScript& s : kTextAiScripts)
                if (s.id == v) return quote(s.name);
            return std::to_string(v);
        case T::Props: return props(v);
        case T::Memory: {
            char b[16];
            std::snprintf(b, sizeof b, "0x%06X", kDeathTable + v * 4);
            return b;
        }
        case T::Unit:
        case T::Number:
        case T::Quantity:
        case T::Text:
        case T::Sound:
        case T::NumUnits:
        case T::Mask: return value(k, v, flags);
        default:
            for (const Word& w : plusWords(k))
                if (w.v == v) return w.w;
            return std::to_string(v);
        }
    }
    std::string props(uint32_t v) const {
        return isPropSet(v) && !names_.props.slots.empty() ? plusPropsText(names_.props, v) : std::to_string(v);
    }
};

// Lua's words, texts, numbers and comments.
class PlusLexer {
public:
    explicit PlusLexer(const std::string& s) : s_(s) {}
    Tok next() {
        skip();
        Tok t;
        t.line = line_;
        if (p_ >= s_.size()) return t;
        const char ch = s_[p_];
        if (ch == '"' || ch == '\'') {
            t.kind = Tok::Str;
            for (++p_; p_ < s_.size() && s_[p_] != ch && s_[p_] != '\n';) {
                if (s_[p_] == '\\' && p_ + 1 < s_.size()) escape(t.text);
                else t.text += s_[p_++];
            }
            if (p_ >= s_.size() || s_[p_] != ch) unterminated = true;
            else ++p_;
        } else if (const size_t level = longBracket(p_); level != std::string::npos) {
            t.kind = Tok::Str;
            t.text = longText(level);
            if (!t.text.empty() && t.text[0] == '\n') t.text.erase(0, 1);  // (Lua leaves the first line end out)
        } else if (isWord(ch) || (ch == '-' && p_ + 1 < s_.size() && std::isdigit(static_cast<unsigned char>(s_[p_ + 1])))) {
            t.kind = Tok::Word;
            const size_t from = p_++;
            while (p_ < s_.size() && isWord(s_[p_])) ++p_;
            t.text = s_.substr(from, p_ - from);
            // (a value of 32 bits above the half: TrigEditPlus writes it below 0)
            if (ch == '-' && t.text.size() <= 11 && t.text.find_first_not_of("0123456789", 1) == std::string::npos)
                if (const long long v = std::atoll(t.text.c_str()); v >= -0x80000000ll) t.text = std::to_string(uint32_t(int32_t(v)));
        } else {
            t.kind = Tok::Punct, t.text = std::string(1, ch);
            ++p_;
        }
        return t;
    }
    bool unterminated = false;

private:
    static bool isWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || static_cast<unsigned char>(c) >= 128; }
    void skip() {
        while (p_ < s_.size()) {
            if (s_[p_] == '\n') ++line_, ++p_;
            else if (std::isspace(static_cast<unsigned char>(s_[p_]))) ++p_;
            else if (s_.compare(p_, 2, "--") == 0) {
                p_ += 2;
                if (const size_t level = longBracket(p_); level != std::string::npos) longText(level);
                else while (p_ < s_.size() && s_[p_] != '\n') ++p_;
            } else break;
        }
    }
    // The "=" signs of a long bracket ([[, [=[) at `at`; npos: there is none.
    size_t longBracket(size_t at) const {
        if (at >= s_.size() || s_[at] != '[') return std::string::npos;
        size_t e = at + 1;
        while (e < s_.size() && s_[e] == '=') ++e;
        return e < s_.size() && s_[e] == '[' ? e - at - 1 : std::string::npos;
    }
    std::string longText(size_t level) {
        const std::string end = "]" + std::string(level, '=') + "]";
        const size_t from = p_ + level + 2;
        size_t to = s_.find(end, from);
        if (to == std::string::npos) unterminated = true, to = s_.size();
        const std::string t = s_.substr(from, to - from);
        line_ += int(std::count(t.begin(), t.end(), '\n'));
        p_ = std::min(s_.size(), to + end.size());
        return t;
    }
    static int hexDigit(char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    }
    // At a backslash (Lua's escapes: \x has two hex digits, a number is decimal with up to three digits).
    void escape(std::string& to) {
        const char e = s_[p_ + 1];
        p_ += 2;
        const size_t k = std::string("nrtabfv").find(e);
        if (k != std::string::npos) {
            to += "\n\r\t\a\b\f\v"[k];
        } else if (e == 'x' && p_ < s_.size() && hexDigit(s_[p_]) >= 0) {
            int v = 0;
            for (int n = 0; n < 2 && p_ < s_.size() && hexDigit(s_[p_]) >= 0; ++n) v = v * 16 + hexDigit(s_[p_++]);
            to += char(v);
        } else if (e == 'u' && p_ < s_.size() && s_[p_] == '{') {  // (a character by its number)
            uint32_t v = 0;
            for (++p_; p_ < s_.size() && hexDigit(s_[p_]) >= 0; ++p_) v = std::min(0x10FFFFu, v * 16 + uint32_t(hexDigit(s_[p_])));
            if (p_ < s_.size() && s_[p_] == '}') ++p_;
            if (v < 0x80) to += char(v);
            else if (v < 0x800) to += char(0xC0 | v >> 6), to += char(0x80 | (v & 63));
            else if (v < 0x10000) to += char(0xE0 | v >> 12), to += char(0x80 | (v >> 6 & 63)), to += char(0x80 | (v & 63));
            else to += char(0xF0 | v >> 18), to += char(0x80 | (v >> 12 & 63)), to += char(0x80 | (v >> 6 & 63)), to += char(0x80 | (v & 63));
        } else if (e == 'z') {  // (the spaces and line ends after it are left out)
            for (; p_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[p_])); ++p_)
                if (s_[p_] == '\n') ++line_;
        } else if (e >= '0' && e <= '9') {
            int v = e - '0';
            for (int n = 1; n < 3 && p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9'; ++n) v = v * 10 + (s_[p_++] - '0');
            to += char(v & 0xFF);
        } else {
            if (e == '\n') ++line_;
            to += e;
        }
    }

    const std::string& s_;
    size_t p_ = 0;
    int line_ = 1;
};

class PlusReader final : public Reader {
public:
    PlusReader(const std::string& text, StringTable& strings, const ClassicTextNames& names)
        : Reader(text, strings, names), plus_(text), props(names.props) {}

private:
    PlusLexer plus_;

public:
    UnitPropSlots props;  // the map's, with the sets that the text added

private:
    Tok lex() override {
        Tok t = plus_.next();
        if (plus_.unterminated) {
            tok_.line = t.line;
            fail("A text or a comment has no end.");
        }
        return t;
    }
    [[noreturn]] void luaCode() const { fail("Lua code is not read here (" + shown() + "): only triggers with their values."); }
    // What is no literal table: said as such, for a script that someone made for Lua.
    [[noreturn]] void unexpected(const std::string& expected) const {
        static const std::set<std::string> code = {"and", "break", "do", "else", "elseif", "end", "for", "function", "goto", "if", "local",
                                                   "nil", "not", "or", "repeat", "return", "then", "until", "while"};
        if (tok_.kind == Tok::Punct && tok_.text == "/") fail("A comment starts with \"--\" here, not \"//\".");
        if ((tok_.kind == Tok::Word && code.count(tok_.text)) || (tok_.kind == Tok::Punct && std::string("+-*/%^#~<>.:[").find(tok_.text[0]) != std::string::npos))
            luaCode();
        fail("Expected " + expected + ", not " + shown() + ".");
    }
    void need(char c, const std::string& where) {
        if (!isPunct(c)) {
            if (tok_.kind == Tok::End) fail(std::string("Expected \"") + c + "\" " + where + ", but the text ends.");
            unexpected(std::string("\"") + c + "\" " + where);
        }
        advance();
    }
    bool separator() {
        if (!isPunct(',') && !isPunct(';')) return false;
        advance();
        return true;
    }
    // The items of a table { a, b; c }, or one item without the brackets.
    template <class Item>
    void items(const std::string& what, Item item) {
        if (!isPunct('{')) return item();
        const int start = tok_.line;
        advance();
        while (!isPunct('}')) {
            if (tok_.kind == Tok::End) fail("The " + what + " that start on line " + std::to_string(start) + " have no closing \"}\".");
            item();
            if (!separator() && !isPunct('}')) unexpected("\",\" or \"}\"");
        }
        advance();
    }

    ClassicTrigger trigger() override {
        if (!isWord("TRIGGER")) unexpected("a trigger (Trigger { ... })");
        const int start = tok_.line;
        advance();
        const bool round = isPunct('(');
        if (round) {
            advance();
            if (!isPunct('{')) fail("This is TrigEdit syntax: choose TrigEdit in the menu above the text.", start);
        }
        need('{', "after Trigger");
        ClassicTrigger t;
        t.conditions = {};
        t.actions = std::vector<ClassicAction>(size_t(kClassicActions));
        while (!isPunct('}')) {
            if (tok_.kind == Tok::End) fail("The trigger that starts on line " + std::to_string(start) + " has no closing \"}\".");
            if (tok_.kind != Tok::Word) unexpected("players, conditions, actions, flag or starting_action");
            const Tok part = tok_;
            const std::string n = norm(part.text);
            if (n != "PLAYERS" && n != "CONDITIONS" && n != "ACTIONS" && n != "FLAG" && n != "STARTING_ACTION")
                unexpected("players, conditions, actions, flag or starting_action");
            advance();
            need('=', "after " + part.text);
            if (n == "PLAYERS") {
                t.players = {};
                items("players", [&] {
                    const Tok v = one();
                    const uint32_t g = plusPlayer(v);
                    if (g >= uint32_t(kClassicGroups)) fail("A trigger cannot be for player " + std::to_string(g) + ".", v.line);
                    t.players[g] = 1;
                });
            } else if (n == "CONDITIONS") {
                int count = 0;
                t.conditions = {};
                items("conditions", [&] {
                    const ClassicCondition c = entry<ClassicCondition>();
                    if (count >= kClassicConditions) fail("A trigger has at most 16 conditions.", entryLine_);
                    t.conditions[size_t(count++)] = c;
                });
            } else if (n == "ACTIONS") {
                int count = 0;
                t.actions.assign(size_t(kClassicActions), ClassicAction{});
                items("actions", [&] {
                    const ClassicAction a = entry<ClassicAction>();
                    if (count >= kClassicActions) fail("A trigger has at most 64 actions.", entryLine_);
                    t.actions[size_t(count++)] = a;
                });
            } else if (n == "FLAG") {
                t.flags = 0;
                items("flags", [&] {
                    const Tok v = one();
                    uint32_t bit = 0;
                    for (const Word& f : kPlusFlags)
                        if (norm(f.w) == norm(v.text)) bit = f.v;
                    if (!bit) fail("Expected one of actexec, preserved, disabled, not " + v.text + ".", v.line);
                    t.flags |= bit;
                });
            } else {
                const Tok v = one();
                const uint32_t a = number(v);
                if (a > 255) fail("starting_action is at most 255.", v.line);
                t.currentAction = uint8_t(a);
            }
            if (!separator() && !isPunct('}')) unexpected("\",\" or \"}\"");
        }
        advance();
        if (round) need(')', "at the end of the trigger");
        if (isPunct(';')) advance();
        return t;
    }

    // One value: a name, a number or a text.
    Tok one() {
        if (tok_.kind != Tok::Word && tok_.kind != Tok::Str) unexpected("a value");
        static const std::set<std::string> code = {"function", "nil", "not"};
        if (tok_.kind == Tok::Word && code.count(tok_.text)) unexpected("a value");
        const Tok t = tok_;
        advance();
        if (tok_.kind == Tok::Punct && std::string("+-*/%^.:([").find(tok_.text[0]) != std::string::npos) luaCode();
        return t;
    }

    static const PlusDef* find(const ClassicCondition*, const std::string& n, int& type) {
        type = 15;
        if (n == "MEMORY") return &kPlusMemory;
        if (n == "MEMORYX") return &kPlusMemoryX;
        if (n == "DEATHSX") return &kPlusDeathsX;
        if (n == "CONDITION") return type = 0, &kPlusCondition;
        return named(plusConditions(), n, type);
    }
    static const PlusDef* find(const ClassicAction*, const std::string& n, int& type) {
        type = 45;
        if (n == "SETMEMORY") return &kPlusSetMemory;
        if (n == "SETMEMORYX") return &kPlusSetMemoryX;
        if (n == "SETDEATHSX") return &kPlusSetDeathsX;
        if (n == "ACTION") return type = 0, &kPlusAction;
        return named(plusActions(), n, type);
    }
    static const PlusDef* named(const std::vector<PlusDef>& defs, const std::string& n, int& type) {
        for (size_t i = 1; i < defs.size(); ++i)
            if (norm(defs[i].name) == n) return type = int(i), &defs[i];
        return nullptr;
    }
    static void make(ClassicCondition& c, int type) { c = type ? makeClassicCondition(uint8_t(type)) : ClassicCondition{}; }
    static void make(ClassicAction& a, int type) { a = type ? makeClassicAction(uint8_t(type)) : ClassicAction{}; }

    // Name(values), or Disabled(Name(values)).
    template <class E>
    E entry() {
        const char* what = std::is_same_v<E, ClassicCondition> ? "condition" : "action";
        entryLine_ = tok_.line;
        if (tok_.kind != Tok::Word) unexpected(std::string("a") + (*what == 'a' ? "n " : " ") + what);
        const bool off = isWord("DISABLED");
        if (off) {
            advance();
            need('(', "after Disabled");
            if (tok_.kind != Tok::Word) unexpected(std::string("a") + (*what == 'a' ? "n " : " ") + what);
        }
        const std::string name = tok_.text;
        int type = 0;
        const PlusDef* d = find(static_cast<const E*>(nullptr), norm(name), type);
        if (!d) {
            static const std::set<std::string> code = {"for", "if", "function", "local", "nil", "not", "while"};
            if (code.count(name)) unexpected(what);
            fail(std::string("There is no ") + what + " \"" + name + "\".", entryLine_);
        }
        advance();
        need('(', "after " + name);
        E e;
        make(e, type);
        size_t n = 0;
        const size_t least = std::min(d->least, d->args.size());
        const auto count = [&](size_t has) {
            fail(name + " has " + (least < d->args.size() ? std::to_string(least) + " to " : "") + std::to_string(d->args.size()) +
                     (d->args.size() == 1 ? " value" : " values") + ", not " + std::to_string(has) + ".", entryLine_);
        };
        while (!isPunct(')')) {
            if (n) need(',', "between the values");
            if (n < d->args.size()) {
                value(e, d->args[n]);
            } else {
                one();  // (one too many: counted for the message)
            }
            ++n;
        }
        if (n < least || n > d->args.size()) count(n);
        advance();
        for (size_t k = n; k < d->args.size(); ++k) {
            if (d->args[k].kind == T::TextFlags) e.flags |= 4;
            else setField(e, d->args[k].field, 0);
        }
        if (d == &kPlusMemoryX || d == &kPlusDeathsX || d == &kPlusSetMemoryX || d == &kPlusSetDeathsX) e.internal = kMask;
        if (off) need(')', "after the " + std::string(what) + " that is turned off");
        if (off) e.flags |= 2;
        else if (type) e.flags &= uint8_t(~2u);
        return e;
    }
    template <class E>
    void value(E& e, const Arg& a) {
        if (a.kind == T::Props && isPunct('{')) return setField(e, a.field, propTable());
        const Tok v = one();
        if (a.kind == T::TextFlags) {
            e.flags = uint8_t((e.flags & ~4u) | (number(v) & 4u));
        } else if (a.kind == T::Memory) {
            const uint32_t at = parse(a.kind, v, e.flags);  // (from the table's start, below it: a player number near 2^32)
            e.player = at < 28 ? at % 12 : at, e.unit = uint16_t(at < 28 ? at / 12 : 0);
        } else {
            setField(e, a.field, plusParse(a.kind, v));
        }
    }
    uint32_t plusPlayer(const Tok& t) const {
        if (t.kind == Tok::Word) {
            const std::string n = norm(t.text);
            for (uint32_t g = 0; g < 27; ++g)
                if (*kPlusGroups[g] && norm(kPlusGroups[g]) == n) return g;
            if (!tryNumber(t)) fail("There is no player \"" + t.text + "\".", t.line);
        }
        return parsePlayer(t);
    }
    uint32_t plusParse(T k, const Tok& t) const {
        uint8_t flags = 0;
        switch (k) {
        case T::Player: return plusPlayer(t);
        case T::Text:
        case T::Sound:
            if (const auto v = tryNumber(t)) {  // (a string of the map by its number)
                if (*v > strings_.size()) fail("The map has no string " + t.text + ".", t.line);
                return *v;
            }
            return parse(k, t, flags);
        case T::Script: {
            const std::string n = norm(t.text);
            if (t.kind == Tok::Str)
                for (const TextAiScript& s : kTextAiScripts)
                    if (norm(s.name) == n) return s.id;
            return parse(k, t, flags);
        }
        case T::Unit:
        case T::Location:
        case T::Switch:
            if (t.kind == Tok::Word && !tryNumber(t)) fail("Expected a name in quotes (\"...\") or a number, not " + t.text + ".", t.line);
            return parse(k, t, flags);
        case T::Number:
        case T::Quantity:
        case T::NumUnits:
        case T::Mask: return parse(k, t, flags);
        case T::Props: return number(t);
        default: {
            std::string list;
            for (const Word& w : plusWords(k)) {
                if (norm(w.w) == norm(t.text)) return w.v;
                list += (list.empty() ? "" : ", ") + std::string(w.w);
            }
            if (const auto v = tryNumber(t)) return *v;
            fail("Expected one of " + list + ", not " + t.text + ".", t.line);
        }
        }
    }
    // { hitpoint = 50, invincible = true }: the number of a set of the map's triggers with these values, else a mark for
    // finish(), which gives it a set when all the text is read.
    uint32_t propTable() {
        const int start = tok_.line;
        if (props.slots.empty()) fail("The unit properties are a number here.");
        UnitPropSlots table;
        table.slots.assign(size_t(UnitPropSlots::kSize), 0);
        uint8_t* b = table.slots.data();
        b[5] = b[6] = b[7] = 100;
        items("unit properties", [&] {
            const PlusProp* p = nullptr;
            for (const PlusProp& q : kPlusProps)
                if (tok_.kind == Tok::Word && (norm(q.name) == norm(tok_.text) || (q.state && !q.bit && isWord("CLOAKED")))) p = &q;
            if (!p) unexpected("a unit property (clocked, burrowed, intransit, hallucinated, invincible, hitpoint, shield, energy, resource, hanger)");
            advance();
            need('=', std::string("after ") + p->name);
            const Tok v = one();
            b[p->state ? 0 : 2] |= uint8_t(1 << p->bit);
            if (p->state) {
                if (v.kind != Tok::Word || (v.text != "true" && v.text != "false")) fail("Expected true or false, not " + v.text + ".", v.line);
                b[14] = uint8_t((b[14] & ~(1 << p->bit)) | (v.text == "true" ? 1 << p->bit : 0));
                return;
            }
            const uint32_t n = number(v), most = p->bytes == 1 ? 255u : p->bytes == 2 ? 65535u : 0xFFFFFFFFu;
            if (n > most) fail(std::string(p->name) + " is at most " + std::to_string(most) + ".", v.line);
            for (int k = 0; k < p->bytes; ++k) b[p->at + k] = uint8_t(n >> (8 * k));
        });
        const std::string text = plusPropsText(table, 1);
        for (uint32_t n : names_.propsInUse)
            if (isPropSet(n) && plusPropsText(props, n) == text) return n;
        for (size_t k = 0; k < new_.size(); ++k)
            if (plusPropsText(new_[k].set, 1) == text) return kNewSet + uint32_t(k);
        new_.push_back({table, start});
        return kNewSet + uint32_t(new_.size() - 1);
    }

    static constexpr uint32_t kNewSet = 0xFFFF0000u;
    struct NewSet {
        UnitPropSlots set;
        int line;
    };
    std::vector<NewSet> new_;

public:
    // Gives the text's new unit properties their sets: one that the triggers used and the text does not (it changes in
    // place), else a free one.
    void finish(std::vector<ClassicTrigger>& triggers) {
        if (new_.empty()) return;
        std::set<uint32_t> now;
        std::set<std::string> texts;
        const auto each = [&](auto f) {
            for (ClassicTrigger& t : triggers)
                for (ClassicAction& a : t.actions)
                    if (a.type == 11) f(a);
        };
        each([&](ClassicAction& a) {
            if (isPropSet(a.number) && now.insert(a.number).second) texts.insert(plusPropsText(props, a.number));
        });
        std::vector<uint32_t> room;  // (a set with a used one's values comes last: classicKeepUnchanged can bring its number back)
        for (uint32_t n : names_.propsInUse)
            if (isPropSet(n) && !now.count(n) && !texts.count(plusPropsText(props, n))) room.push_back(n);
        for (uint32_t n = 1; n <= uint32_t(UnitPropSlots::kCount); ++n)
            if (!props.used[n - 1] && !now.count(n) && !names_.propsInUse.count(n)) room.push_back(n);
        for (uint32_t n : names_.propsInUse)  // (the last ones: with the values of a used set)
            if (isPropSet(n) && !now.count(n) && texts.count(plusPropsText(props, n))) room.push_back(n);
        for (size_t k = 0; k < new_.size(); ++k) {
            if (k >= room.size()) fail("The map has no free unit properties (64 different ones at most).", new_[k].line);
            std::copy(new_[k].set.slots.begin(), new_[k].set.slots.end(), props.slots.begin() + std::ptrdiff_t(room[k] - 1) * UnitPropSlots::kSize);
            props.used[room[k] - 1] = 1;
        }
        each([&](ClassicAction& a) {
            if (a.number >= kNewSet && a.number - kNewSet < new_.size()) a.number = room[a.number - kNewSet];
        });
    }
};
