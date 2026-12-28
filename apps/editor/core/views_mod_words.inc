// The words of the plugin mtl's conditions and numbers with the names that the user sees, and what the numbers beside them are
// (included by views_mod_settings.inc). The meanings are those of the plugin's source (its expr.rs, and bw_dat's).

namespace modset {

// What a number is.
enum class Is { Number, Points, Percent, Unit, Order, Player, Tileset, Upgrade, Tech, Weapon, Frames };
struct Word {
    const char* id;
    const wchar_t* name;
    const wchar_t* section;
    const wchar_t* no = nullptr;  // a yes or no word: its other form
    Is is = Is::Number;           // a number: what it is
    std::vector<Is> args{};
    const char* beside = "";      // a number: the comparison that a new condition has
};
inline const std::vector<Word>& words() {
    static const std::vector<Word> w = {
        {"burrowed", L"Burrowed", L"Unit", L"Not burrowed"},
        {"cloaked", L"Cloaked", L"Unit", L"Not cloaked"},
        {"self_cloaked", L"Cloaked by itself", L"Unit", L"Not cloaked by itself"},
        {"arbiter_cloaked", L"Cloaked by Arbiter", L"Unit", L"Not cloaked by Arbiter"},
        {"completed", L"Complete", L"Unit", L"Not complete"},
        {"disabled", L"Disabled", L"Unit", L"Not disabled"},
        {"hallucination", L"Hallucination", L"Unit", L"Not a hallucination"},
        {"parasited", L"Parasited", L"Unit", L"Not parasited"},
        {"blind", L"Blind", L"Unit", L"Not blind"},
        {"under_storm", L"Under Psionic Storm", L"Unit", L"Not under Psionic Storm"},
        {"under_dweb", L"Under Disruption Web", L"Unit", L"Not under Disruption Web"},
        {"in_transport", L"In transport", L"Unit", L"Not in transport"},
        {"in_bunker", L"In Bunker", L"Unit", L"Not in Bunker"},
        {"carrying_minerals", L"Carries minerals", L"Unit", L"Carries no minerals"},
        {"carrying_gas", L"Carries gas", L"Unit", L"Carries no gas"},
        {"carrying_powerup", L"Carries powerup", L"Unit", L"Carries no powerup"},
        {"building", L"A building", L"Unit", L"Not a building"},
        {"landed_building", L"Landed building", L"Unit", L"Not a landed building"},
        {"lifted_off", L"Lifted off", L"Unit", L"Not lifted off"},
        {"building_unit", L"Trains a unit", L"Unit", L"Trains no unit"},
        {"unit_id", L"Unit type", L"Unit values", nullptr, Is::Unit, {}, "== 0"},
        {"hitpoints", L"Hit points", L"Unit values", nullptr, Is::Points, {}, "< 10240"},
        {"hitpoints_percent", L"Hit points %", L"Unit values", nullptr, Is::Percent, {}, "< 50"},
        {"shields", L"Shields", L"Unit values", nullptr, Is::Points, {}, "< 10240"},
        {"shields_percent", L"Shields %", L"Unit values", nullptr, Is::Percent, {}, "< 50"},
        {"energy", L"Energy", L"Unit values", nullptr, Is::Points, {}, ">= 12800"},
        {"max_energy", L"Maximum energy", L"Unit values", nullptr, Is::Points, {}, ">= 51200"},
        {"matrix_hitpoints", L"Defensive Matrix points", L"Unit values", nullptr, Is::Points, {}, "> 0"},
        {"kills", L"Kills", L"Unit values", nullptr, Is::Number, {}, ">= 1"},
        {"order", L"Order", L"Unit values", nullptr, Is::Order, {}, "== 0"},
        {"sigorder", L"Order signals", L"Unit values", nullptr, Is::Number, {}, "!= 0"},
        {"speed", L"Current speed", L"Unit values", nullptr, Is::Number, {}, "> 0"},
        {"sight_range", L"Sight range", L"Unit values", nullptr, Is::Number, {}, "> 0"},
        {"sight_range_ignore_blind", L"Sight range, not blind", L"Unit values", nullptr, Is::Number, {}, "> 0"},
        {"attack_range", L"Attack range", L"Unit values", nullptr, Is::Number, {Is::Weapon}, "> 0"},
        {"weapon_id", L"Tooltip weapon", L"Unit values", nullptr, Is::Weapon, {}, "== 0"},
        {"fighters", L"Fighters", L"Unit values", nullptr, Is::Number, {}, ">= 1"},
        {"mines", L"Spider Mines", L"Unit values", nullptr, Is::Number, {}, ">= 1"},
        {"carried_resource_amount", L"Carried resources", L"Unit values", nullptr, Is::Number, {}, "> 0"},
        {"acid_spore_count", L"Acid Spores", L"Unit values", nullptr, Is::Number, {}, ">= 1"},
        {"ground_cooldown", L"Ground attack cooldown", L"Timers", nullptr, Is::Number, {}, "== 0"},
        {"air_cooldown", L"Air attack cooldown", L"Timers", nullptr, Is::Number, {}, "== 0"},
        {"spell_cooldown", L"Spell cooldown", L"Timers", nullptr, Is::Number, {}, "== 0"},
        {"stim_timer", L"Stim Packs timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"ensnare_timer", L"Ensnare timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"lockdown_timer", L"Lockdown timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"stasis_timer", L"Stasis Field timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"maelstrom_timer", L"Maelstrom timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"irradiate_timer", L"Irradiate timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"matrix_timer", L"Defensive Matrix timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"death_timer", L"Death timer", L"Timers", nullptr, Is::Number, {}, "> 0"},
        {"player", L"Owner", L"Player", nullptr, Is::Player, {}, "== 0"},
        {"tech", L"Has technology", L"Player", L"Does not have technology", Is::Number, {Is::Player, Is::Tech}},
        {"upgrade", L"Upgrade level", L"Player", nullptr, Is::Number, {Is::Player, Is::Upgrade}, ">= 1"},
        {"minerals", L"Minerals", L"Player", nullptr, Is::Number, {}, ">= 100"},
        {"gas", L"Gas", L"Player", nullptr, Is::Number, {}, ">= 100"},
        {"unit_count_completed", L"Complete units", L"Player", nullptr, Is::Number, {Is::Player, Is::Unit}, ">= 1"},
        {"unit_count_any", L"All units", L"Player", nullptr, Is::Number, {Is::Player, Is::Unit}, ">= 1"},
        {"deaths", L"Deaths", L"Player", nullptr, Is::Number, {Is::Player, Is::Unit}, ">= 1"},
        {"on_creep", L"On creep", L"Game", L"Not on creep"},
        {"terrain_protection", L"On protected ground", L"Game", L"Not on protected ground"},
        {"on_unbuildable", L"On unbuildable ground", L"Game", L"Not on unbuildable ground"},
        {"frame_count", L"Game time", L"Game", nullptr, Is::Frames, {}, ">= 1429"},
        {"tileset", L"Tileset", L"Game", nullptr, Is::Tileset, {}, "== 0"},
    };
    return w;
}
inline const Word* wordOf(const std::string& id) {
    for (const Word& w : words())
        if (id == w.id) return &w;
    return nullptr;
}
// The word with its first values: "deaths(player, 0)".
inline std::string wordText(const Word& w) {
    std::string out = w.id;
    for (size_t k = 0; k < w.args.size(); ++k) out += (k ? ", " : "(") + std::string(w.args[k] == Is::Player ? "player" : "0");
    return w.args.empty() ? out : out + ")";
}
// The conditions of the list: a word's id, with "!" before it for its other form.
inline std::vector<ListPickItem> conditionItems() {
    std::vector<ListPickItem> out;
    for (const Word& w : words()) {
        out.push_back({tr(w.name), tr(w.section), w.id});
        if (w.no) out.push_back({tr(w.no), tr(w.section), std::string("!") + w.id});
    }
    return out;
}
inline std::string newCondition(const std::string& item) {
    const bool no = item.starts_with('!');
    const Word* w = wordOf(item.substr(no ? 1 : 0));
    return !w ? "" : w->no ? (no ? "!" : "") + wordText(*w) : wordText(*w) + " " + w->beside;
}
// The words that a formula can take, for Insert value.
inline std::vector<ListPickItem> formulaItems(bool conditions) {
    std::vector<ListPickItem> out;
    for (const Word& w : words())
        if (conditions || !w.no) out.push_back({tr(w.name), tr(w.section), wordText(w)});
    return out;
}
inline const std::vector<std::pair<const char*, const wchar_t*>>& comparisons() {
    static const std::vector<std::pair<const char*, const wchar_t*>> c = {{"==", L"is"}, {"!=", L"is not"}, {"<", L"below"}, {"<=", L"at most"}, {">", L"above"}, {">=", L"at least"}};
    return c;
}
inline bool isEntry(Is is) { return is == Is::Unit || is == Is::Order || is == Is::Upgrade || is == Is::Tech || is == Is::Weapon; }
inline const char* datOf(Is is) { return is == Is::Unit ? "units" : is == Is::Order ? "orders" : is == Is::Upgrade ? "upgrades" : is == Is::Tech ? "techdata" : is == Is::Weapon ? "weapons" : ""; }

// The values that a tooltip's text can have (mtl's status_screen.rs).
inline std::vector<ListPickItem> tooltipItems() {
    static const std::vector<std::pair<const char*, const wchar_t*>> all = {
        {"{weapon_name}", L"Weapon name"}, {"{damage}", L"Damage"}, {"{damage_type}", L"Damage type"}, {"{cooldown}", L"Weapon cooldown"}, {"{base_weapon_upgrade_bonus}", L"Bonus for each upgrade"},
        {"{weapon_upgrade_bonus}", L"Bonus from upgrades"}, {"{weapon_upgrade_name}", L"Weapon upgrade name"}, {"{base_armor}", L"Armor"}, {"{armor_type}", L"Armor type"},
        {"{armor_upgrade_bonus}", L"Armor from upgrades"}, {"{armor_upgrade_name}", L"Armor upgrade name"}, {"{shield_upgrade_bonus}", L"Shield armor from upgrades"}};
    std::vector<ListPickItem> out;
    for (const auto& [id, name] : all) out.push_back({tr(name), tr(L"Tooltip"), id});
    for (const Word& w : words())
        if (!w.no) out.push_back({tr(w.name), tr(w.section), "{expr(" + wordText(w) + ")}"});
    return out;
}
// A game text as a tooltip's own text: the file's forms of { } \ and the control characters.
inline std::string ownTextOf(const std::string& game) {
    std::string out;
    for (const char ch : game) {
        const auto b = static_cast<unsigned char>(ch);
        char hex[8];
        if (ch == '{' || ch == '}') out += std::string(2, ch);
        else if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (b < 0x20) std::snprintf(hex, sizeof hex, "\\x%02x", unsigned(b)), out += hex;
        else out += ch;
    }
    return out;
}

// Decimal numbers that a person types: "2.5", "2,5". None: not a number.
inline std::optional<double> decimal(std::string s) {
    s = trimmed(s);
    std::replace(s.begin(), s.end(), ',', '.');
    if (s.empty() || s.find_first_not_of("0123456789.-") != s.npos) return std::nullopt;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    return end == s.c_str() || *end ? std::nullopt : std::optional<double>(v);
}
// As few digits as it needs, `most` after the point.
inline std::wstring decimalText(double v, int most = 2) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", most, v);
    std::string s = b;
    if (s.find('.') != s.npos) {
        s.erase(s.find_last_not_of('0') + 1);
        if (s.back() == '.') s.pop_back();
    }
    return widen(s == "-0" ? "0" : s);
}
// How a stored number shows and is typed: a number of `each` stored steps (hit points: 256).
struct Shown {
    double each = 1;         // the stored number for one shown
    int decimals = 0;
    const wchar_t* unit = L"";  // after the number
    long long by = 1;        // a step of the wheel and the arrows, stored
    long long plus = 0;      // added to the stored number (a timer that counts from n to 0)
    const wchar_t* never = nullptr;  // the text of a number below 0
    std::wstring text(long long v) const { return never && v < 0 ? std::wstring(tr(never)) : each == 1 ? std::to_wstring(v) : decimalText(double(v + plus) / each, decimals); }
    std::optional<long long> read(const std::string& t) const {
        if (never && widen(trimmed(t)) == tr(never)) return -1;
        if (each == 1) {
            const std::string s = trimmed(t), d = s.starts_with('-') ? s.substr(1) : s;
            const bool hex = d.starts_with("0x");
            if (d.empty() || d.size() > 10 || (hex ? d.size() < 3 || d.find_first_not_of("0123456789abcdefABCDEF", 2) != d.npos : d.find_first_not_of("0123456789") != d.npos)) return std::nullopt;
            return std::strtoll(hex ? d.c_str() + 2 : d.c_str(), nullptr, hex ? 16 : 10) * (s.starts_with('-') ? -1 : 1);
        }
        const auto v = decimal(t);
        if (never && v && *v < 0) return -1;
        return v && std::abs(*v * each) < 1e15 ? std::optional<long long>(never ? std::max(0LL, std::llround(*v * each) - plus) : std::llround(*v * each) - plus) : std::nullopt;  // (never: only its word)
    }
};
inline Shown plainNumber() { return {}; }
inline Shown secondsNumber(int decimals = 1) { return {stardraft::kGameFramesPerSecond, decimals, L"s", 24}; }  // (frames)
inline Shown pointsNumber() { return {256, 2, L"", 256}; }
inline Shown percentNumber() { return {1, 0, L"%"}; }
inline Shown regenNumber() { return {256 / stardraft::kGameFramesPerSecond, 2, L"per second"}; }  // (1/256 in each frame)
// The timers of larvae and creep count in steps of 9 frames, and act one step after 0; below 0 they never act. An aura's number is added to it.
inline Shown buildingTimer(bool added) { return {stardraft::kGameFramesPerSecond / 9, 2, L"s", 1, added ? 0 : 1, added ? nullptr : L"never"}; }
inline Shown supplyNumber() { return {2, 1, L"", 2}; }

}  // namespace modset
