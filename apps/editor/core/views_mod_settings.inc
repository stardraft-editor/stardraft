// The settings of the plugin mtl on the Mod page (included by views_mod_page.inc): each value with the game's own names and
// pictures. Units, weapons, images and orders come from the pickers of the Data workspace, and the sections that can be there
// more than once (upgrades, auras, status panel tooltips) are lists. A value that a control cannot show is its text.
// Every change writes only its own lines of samase\mtl.ini (stardraft::mod_plugins).

// The program's (sdl_data_extras.inc): an entry's picture, and the list picker under `at` of `from`, for one value or for more.
draw::Image modSettingPicture(const std::string& dat, int v);
void modSettingDrawImage(draw::Canvas& c, int image, draw::Rect r);  // an entry of images.dat, small, in the middle of r
bool modSettingPick(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, const std::string& now, std::string& out);
bool modSettingPickMore(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, std::set<std::string>& checked);

namespace modset {

inline std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
    size_t k = 0;
    while (k < s.size() && (s[k] == ' ' || s[k] == '\t')) ++k;
    return s.substr(k);
}
// The parts between the commas that are in no ( ).
inline std::vector<std::string> parts(const std::string& s, char by = ',') {
    std::vector<std::string> out;
    int depth = 0;
    std::string one;
    for (const char ch : s) {
        depth += (ch == '(') - (ch == ')');
        if (ch == by && depth <= 0) out.push_back(trimmed(std::exchange(one, {})));
        else one += ch;
    }
    if (one = trimmed(one); !one.empty()) out.push_back(one);
    return out;
}
inline std::string joined(const std::vector<std::string>& list) {
    std::string out;
    for (const std::string& s : list) out += (out.empty() ? "" : ", ") + s;
    return out;
}
// A number as mtl reads it (decimal or 0x); -1: not one.
inline int numberOf(const std::string& text) {
    const bool hex = text.starts_with("0x");
    const std::string d = text.substr(hex ? 2 : text.starts_with('+') ? 1 : 0);
    if (d.empty() || d.size() > 8 || d.find_first_not_of(hex ? "0123456789abcdefABCDEF" : "0123456789") != d.npos) return -1;
    return int(std::strtol(d.c_str(), nullptr, hex ? 16 : 10));
}
// The numbers of `now` that are still in `keep`, as they are in the file, then the new ones.
inline std::string withNumbers(const std::string& now, std::set<int> keep) {
    std::vector<std::string> out;
    for (const std::string& t : parts(now))
        if (keep.erase(numberOf(t))) out.push_back(t);
    for (const int n : keep) out.push_back(std::to_string(n));
    return joined(out);
}

enum class Kind { Units, Weapons, Unit, Image, Players, Radius, States, Color, Palette, Flag, Long, Condition, Expression, Text };
struct Key {
    const char* key;
    const wchar_t* name;
    Kind kind = Kind::Expression;  // (a number, or a formula)
};
// What the sections that repeat can have (mtl's own list), in the order of the menu that adds one.
inline const std::vector<Key>& effects() {
    static const std::vector<Key> k = {{"hp_regen", L"Life regeneration"}, {"shield_regen", L"Shield regeneration"}, {"energy_regen", L"Energy regeneration"}, {"resource_regen", L"Resource regeneration"},
                                       {"cooldown", L"Attack cooldown"}, {"ground_cooldown", L"Ground attack cooldown"}, {"air_cooldown", L"Air attack cooldown"}, {"unload_cooldown", L"Unload cooldown"},
                                       {"larva_timer", L"Larva timer"}, {"creep_spread_timer", L"Creep spread timer"}, {"mineral_harvest_time", L"Mineral harvest time"}, {"gas_harvest_time", L"Gas harvest time"},
                                       {"mineral_harvest_reduce", L"Minerals taken from field"}, {"mineral_harvest_carry", L"Minerals carried"}, {"gas_harvest_reduce", L"Gas taken from geyser"},
                                       {"gas_harvest_carry", L"Gas carried"}, {"gas_harvest_carry_depleted", L"Gas carried, depleted geyser"}, {"set_unit_id", L"Change into unit", Kind::Unit},
                                       {"show_energy", L"Show energy", Kind::Flag}, {"show_shields", L"Show shields", Kind::Flag}};
    return k;
}
inline const std::vector<Key>& keysOf(const std::string& section) {
    static const auto with = [](std::vector<Key> k, std::vector<Key> more) {
        k.insert(k.end(), effects().begin(), effects().end());
        k.insert(k.end(), more.begin(), more.end());
        return k;
    };
    static const std::vector<Key> upgrade = with({{"units", L"Units", Kind::Units}, {"condition", L"Condition", Kind::Condition}, {"state", L"Unit state", Kind::States}},
                                                 {{"player_color", L"Player color", Kind::Color}, {"player_color_palette", L"Player color palette", Kind::Palette}});
    static const std::vector<Key> aura = with({{"source_unit", L"From units", Kind::Units}, {"source_condition", L"From units, condition", Kind::Condition}, {"radius", L"Radius", Kind::Radius}, {"affected_players", L"Players", Kind::Players},
                                               {"target_condition", L"Condition", Kind::Condition}, {"overlay", L"Image above unit", Kind::Image}, {"underlay", L"Image below unit", Kind::Image}}, {});
    static const std::vector<Key> tooltip = {{"units", L"Units", Kind::Units}, {"weapons", L"Weapons", Kind::Weapons}, {"condition", L"Condition", Kind::Condition}, {"text", L"Text", Kind::Long}};
    return section.starts_with("upgrade") ? upgrade : section == "aura" ? aura : tooltip;
}
inline const Key* keyOf(const std::string& section, const std::string& key) {
    for (const Key& k : keysOf(section))
        if (key == k.key) return &k;
    return nullptr;
}
inline std::wstring playerName(int p) { return p == 13 ? tr(L"Own") : p == 14 ? tr(L"Enemies") : p == 15 ? tr(L"Allies") : tr(L"Player ") + std::to_wstring(p + 1); }
struct State {
    const char* id;
    const wchar_t* name;
};
inline const std::vector<State>& states() {
    static const std::vector<State> s = {{"burrowed", L"Burrowed"}, {"self_cloaked", L"Cloaked by itself"}, {"arbiter_cloaked", L"Cloaked by Arbiter"},
                                         {"incomplete", L"Not complete"}, {"disabled", L"Disabled"}, {"damaged", L"Damaged"}};
    return s;
}
// The picture beside a setting's name: what the setting is about, from the game.
inline std::pair<const char*, int> pictureOf(const std::string& key) {
    static const std::map<std::string, std::pair<const char*, int>> all = {
        {"zerg_max", {"units", 42}}, {"terran_max", {"units", 109}}, {"protoss_max", {"units", 156}}, {"stim", {"techdata", 0}}, {"lockdown", {"techdata", 1}}, {"matrix", {"techdata", 6}},
        {"irradiate", {"techdata", 7}}, {"plague", {"techdata", 15}}, {"ensnare", {"techdata", 17}}, {"hallucination_death", {"techdata", 20}}, {"stasis", {"techdata", 22}},
        {"maelstrom", {"techdata", 31}}, {"acid_spores", {"units", 62}}, {"return_cargo_softcode", {"units", 7}}, {"zerg_training", {"units", 131}}};
    const auto i = all.find(key);
    return i == all.end() ? std::pair<const char*, int>{nullptr, 0} : i->second;
}

// An entry's name; one that the game does not have also with its number.
inline std::wstring entryText(const std::string& dat, int id) {
    std::wstring t = argName(dat.c_str(), id);
    if (dat == "upgrades" && dataState().mod && t.starts_with(L"Unknown"))  // (not used in the game: the mod's own label)
        if (const std::wstring label = statString(entryNameString(dat, id)); !label.empty()) t = label;
    if (const DatSchema* s = DatSchema::find(dat); s && id >= s->entries) t += L" #" + std::to_wstring(id);
    return t;
}
// The number of the game text that a tooltip takes ("STAT_TXT:key"); 0: it has a text of its own, or no such key.
inline int textOf(const std::string& value) { return value.starts_with("STAT_TXT:") ? dataExtras().strings.find(trimmed(value.substr(9))) + 1 : 0; }

}  // namespace modset
using modset::entryText;
#include "views_mod_words.inc"
bool shellPopupMenuAt(draw::View& from, draw::Point at, std::vector<stardraft::kit::MenuItem> items, const std::wstring& on, stardraft::kit::MenuOptions opts);  // (the host)
void shellSetClipboardText(const std::string& utf8);  // (shell_sdl.inc)
std::string shellClipboardText();

class ModSettingsPart {
public:
    struct Hit {
        draw::Rect r;
        std::function<void()> click;  // (none: only the menu)
        std::wstring tip;
        std::function<void(int)> step;                 // the wheel and the arrows: the value after it (1), or before it (-1)
        std::function<void(draw::Point)> menu;         // the right button
        bool hover = false;                            // only there under the mouse: Tab does not go to it (the menu has it)
    };
    // Starts a paint: what is painted from now on is on `v`, with the mouse at `mouse`; the click areas go into `hits`.
    void begin(draw::View& v, draw::Canvas& c, draw::Point mouse, std::vector<Hit>& hits) { v_ = &v, c_ = &c, mouse_ = mouse, hits_ = &hits; }
    static int controlLeft(int x0) { return x0 + scale(230); }
    void forget() { open_.clear(), page_ = 0; }
    // Shows the setting of a line of the file (from 0): its tab, its section open. `lineY` is where it is after the next paint.
    // False: only the text of the file has it.
    bool show(int line) {
        int upgrade = 0, level = 0, a = 0, t = 0;
        for (const auto& s : sections()) {
            const int end = s.lines.empty() ? s.line : s.lines.back().line;
            const std::string key = upgradeOf(s.name, upgrade, level) ? "u" + std::to_string(upgrade) : s.name == "aura" ? "a" + std::to_string(a++) : s.name.starts_with("status_screen") ? "t" + std::to_string(t++) : "";
            if (line < s.line || line > end) continue;
            bool simple = false;  // (of a key that is there twice, the last one shows)
            for (const mp::Setting& one : mp::settings()) simple = simple || lineOf(one) == line;
            if (key.empty() && !simple) return false;
            if (!key.empty()) open_.insert(key);
            page_ = key.empty() ? General : key[0] == 'u' ? Upgrades : key[0] == 'a' ? Auras : Tooltips;
            goLine_ = line, lineY = -1;
            return true;
        }
        return false;
    }
    int lineY = -1;
    void seen(int line, int y) {
        if (line >= 0 && line == goLine_) goLine_ = -1, lineY = y;
    }
    // The line that counts for a setting (-1: none).
    int lineOf(const mp::Setting& s) {
        int out = -1;
        for (const auto& sec : sections())
            for (const auto& l : sec.lines)
                if (sec.name == s.section && l.key == s.key) out = l.line;
        return out;
    }

    // The page's tabs: Maps, Plugins and, with mtl on, its settings.
    enum Tab { Maps, Plugins, General, Upgrades, Auras, Tooltips };
    Tab tabs(int x, int& y, bool settings) {
        static const wchar_t* const names[] = {L"Maps", L"Plugins", L"Settings", L"Upgrades", L"Auras", L"Tooltips"};
        const int n = settings ? 6 : 2;
        if (page_ >= n) page_ = Plugins;
        for (int k = 0; k < n; ++k) {
            const std::wstring name = tr(names[k]);
            const draw::Rect r{x, y, x + c_->measure(name) + scale(28), y + scale(28)};
            const draw::Color col = kitpaint::drawSegmentFace(*c_, r, k == 0, k == n - 1, page_ == k, over(r));
            c_->text(r, name, col, draw::kCenter | draw::kMiddle);
            hit(r, [this, k] { page_ = k, turned = true, v_->invalidate(); });
            x = r.right;
        }
        y += scale(44);
        return Tab(page_);
    }
    bool turned = false;  // another tab: the page starts at its top
    // A setting's name with its picture.
    void name(draw::Rect r, const std::string& key, const std::wstring& text) {
        c_->fill({r.left, r.bottom - 1, r.right, r.bottom}, kBorder);
        if (const auto [dat, id] = modset::pictureOf(key); dat)
            if (const draw::Image img = modSettingPicture(dat, id)) c_->fitted(img, {r.left, r.top + scale(3), r.left + scale(26), r.top + scale(27)});
        c_->text({r.left + scale(34), r.top, controlLeft(r.left) - scale(8), r.top + scale(30)}, text, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
    }

    // The row of a setting with one place in the file (not a color). Returns its bottom.
    int setting(int x0, int y, int w, const mp::Setting& s) {
        const std::string key = s.key;
        const std::wstring label = tr(widen(s.name)), tip = widen(std::string("[") + s.section + "] " + s.key);
        Flow f = flow(x0, y, w);
        const auto now = mp::value(gModPage.ini, s.section, s.key);
        const bool bad = now && !mp::valueProblem(s, *now).empty();
        const auto set = [this, &s, label](const std::string& was, std::optional<std::string> v) { apply(was, label, mp::withValue(was, s.section, s.key, v)); };
        seen(lineOf(s), y);
        if (key == "unit_deaths") {
            timedUnits(f, s, label);
        } else if (key == "can_rally" && !bad) {
            numbers(f, "units", now.value_or(""), label, 0, [set](const std::string& was, const std::string& v) { set(was, v.empty() ? std::nullopt : std::optional(v)); });
        } else if (key == "default_order" && !bad) {
            orders(f, now.value_or(""), label, set);
        } else if (s.type == mp::SettingType::Switch && !bad) {
            const bool on = now && isOn(*now);
            const draw::Rect r{f.left, y, f.left + scale(60), y + scale(30)};
            kitpaint::drawCheck(*c_, r, L"", on, over(r));
            hit(r, [set, on] { set(gModPage.ini, on ? std::nullopt : std::optional<std::string>("true")); }, tip);
        } else if (s.type == mp::SettingType::Number && !bad) {
            Num n;
            const std::string section = s.section;
            n.shown = section == "supplies" ? modset::supplyNumber() : modset::secondsNumber();  // (the timers and the cycle of the light: frames)
            n.max = section == "supplies" ? 0x7FFFFFFE : 0x7FFFFFFF, n.clear = true, n.set = now.has_value();
            // (what the game has: the supply, and light that does not change; the times of its timers are not known here)
            const bool known = section != "timers";
            n.now = now ? int64_t(std::strtoull(now->c_str(), nullptr, now->starts_with("0x") ? 16 : 10)) : section == "supplies" ? 400 : 0;
            numberChip(f, n, label, [set](const std::string& was, std::optional<long long> v) { set(was, v ? std::optional(std::to_string(*v)) : std::nullopt); }, now ? tip + L" = " + widen(*now) : tip,
                       now || known ? L"" : tr(L"Default"));
        } else {
            chip(f, now ? widen(*now) : tr(L"Default"), [this, &s, set, label](draw::Rect at) {
                const std::string was = gModPage.ini;
                const auto old = mp::value(was, s.section, s.key);
                if (const auto v = ask(at, label, old.value_or(""), s.section, s.key)) set(was, v->empty() ? std::nullopt : v);
            }, tip, !now, bad);
        }
        const int bottom = f.y + scale(32);
        rowMenu({x0, y, x0 + w, bottom}, s.section, s.key, now, label, now ? std::function<void(const std::string&)>([set](const std::string& was) { set(was, std::nullopt); }) : nullptr,
                [set](const std::string& was, const std::string& v) { set(was, v); }, tr(L"Use default"));
        name({x0, y, x0 + w, bottom}, key, label);
        return bottom;
    }
    // The settings with a unit in their name or with a place for each unit: the orders of a unit's rally point, and the bunkers.
    int perUnit(int x0, int y, int w, const std::string& group) {
        const std::vector<mp::SettingSection>& all = sections();
        if (group == "Rally point")
            for (const auto& s : all)
                for (const auto& l : s.lines) {
                    if (s.name != "rally" || !l.key.starts_with("unit.")) continue;
                    const int u = modset::numberOf(l.key.substr(5));
                    if (u < 0 || !mp::lineProblemOf(s.name, l.key, l.value).empty()) continue;
                    Flow f = flow(x0, y, w);
                    const int top = y;
                    orders(f, l.value, entryText("units", u), [this, l, u](const std::string& was, std::optional<std::string> v) { apply(was, entryText("units", u), v ? mp::withLineValue(was, l.line, *v) : mp::withoutLine(was, l.line)); });
                    const draw::Rect whole{x0, top, x0 + w, f.y + scale(32)}, r{x0, top, x0 + w, top + scale(32)};
                    removeButton(whole, [this, l, u] { apply(gModPage.ini, entryText("units", u), mp::withoutLine(gModPage.ini, l.line)); });
                    c_->fill({r.left, whole.bottom - 1, r.right, whole.bottom}, kBorder);
                    if (const draw::Image img = modSettingPicture("units", u)) c_->fitted(img, {r.left, r.top + scale(3), r.left + scale(26), r.bottom - scale(3)});
                    c_->text({r.left + scale(34), r.top, f.left - scale(8), r.bottom}, entryText("units", u), kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                    y = whole.bottom;
                }
        if (group == "Orders") {
            const std::wstring label = tr(L"Bunkers");
            Flow f = flow(x0, y, w);
            const int top = y;
            for (const auto& s : all)
                for (const auto& l : s.lines) {
                    if (s.name != "orders" || l.key != "bunker_unit") continue;
                    std::vector<std::string> p = modset::parts(l.value);
                    const bool good = p.size() == 3 && mp::lineProblemOf(s.name, l.key, l.value).empty();
                    if (!good) {
                        textChip(f, l, s.name, label);
                        continue;
                    }
                    if (f.x > f.left) f.x = f.left, f.y += scale(32);
                    const auto put = [this, l, p, label](const std::string& was, size_t k, const std::string& v) {
                        auto q = p;
                        q[k] = v;
                        apply(was, label, mp::withLineValue(was, l.line, modset::joined(q)));
                    };
                    const auto pick = [this, p, put, label](size_t k, const char* dat) {
                        return [this, p, put, label, k, dat](draw::Rect at) {
                            const std::string was = gModPage.ini;
                            std::string v;
                            if (modSettingPick(*v_, at, label, ::entryItems(dat), std::to_string(modset::numberOf(p[k])), v)) put(was, k, v);
                        };
                    };
                    tile(f, "units", modset::numberOf(p[0]), pick(0, "units"), [this, l, label] { apply(gModPage.ini, label, mp::withoutLine(gModPage.ini, l.line)); });
                    seen(l.line, f.y);
                    choice(f, entryText("sprites", modset::numberOf(p[1])), {label, [] { return ::entryItems("sprites"); }, std::to_string(modset::numberOf(p[1])), [put](const std::string& was, const std::string& v) { put(was, 1, v); }},
                           tr(L"Sprite of the attack"), "sprites", modset::numberOf(p[1]));
                    const auto many = [] {  // (the plugin turns the sprite by a power of 2, at most 16)
                        std::vector<ListPickItem> items;
                        for (const int n : {1, 2, 4, 8, 16}) items.push_back({std::to_wstring(n) + tr(n == 1 ? L" direction" : L" directions"), L"", std::to_string(n)});
                        return items;
                    };
                    const int turns = modset::numberOf(p[2]);
                    choice(f, std::to_wstring(turns) + tr(turns == 1 ? L" direction" : L" directions"), {label, many, std::to_string(turns), [put](const std::string& was, const std::string& v) { put(was, 2, v); }}, tr(L"Directions that the sprite has"));
                }
            add(f, tr(L"Add unit"), [this, label](draw::Rect at) {
                const std::string was = gModPage.ini;
                std::string u;
                if (!modSettingPick(*v_, at, label, ::entryItems("units"), "", u)) return;
                const auto s = lastSection(was, "orders");
                const std::string v = u + ", 377, 8";  // (the game's own bunker attack)
                apply(was, label, s ? mp::withNewLine(was, *s, "bunker_unit", v) : mp::withNewSection(was, "orders", {{"bunker_unit", v}}));
            });
            y = f.y + scale(32);
            name({x0, top, x0 + w, y}, "", label);
        }
        return y;
    }

    // The upgrades: one row for each, with the units that it changes; open: its levels and what each one does.
    int upgrades(int x0, int y, int w) {
        std::vector<int> order;
        std::map<int, std::vector<const mp::SettingSection*>> of;
        const std::vector<mp::SettingSection>& all = sections();
        for (const auto& s : all) {
            int id = 0, level = 0;
            if (!upgradeOf(s.name, id, level)) continue;
            if (of[id].empty()) order.push_back(id);
            of[id].push_back(&s);
        }
        for (const int id : order) {
            const std::string key = "u" + std::to_string(id);
            std::vector<int> units;
            for (const auto* s : of[id])
                for (const auto& l : s->lines)
                    if (l.key == "units")
                        for (const std::string& t : modset::parts(l.value))
                            if (const int u = modset::numberOf(t); u >= 0 && std::find(units.begin(), units.end(), u) == units.end()) units.push_back(u);
            const std::wstring title = entryText("upgrades", id);
            y = head(x0, y, w, key, title, modSettingPicture("upgrades", id), "units", units, {}, [this, id, title](draw::Point at) {
                std::vector<stardraft::kit::MenuItem> items{menuItem(tr(L"Open in Data"), UiIcon::OpenExternal, [id] { dataGoTo("upgrades", id); }), menuLine(),
                                                             menuItem(tr(L"Delete"), UiIcon::Delete, [this, id, title] {
                                                                 std::string now = gModPage.ini;
                                                                 const auto all = sections();
                                                                 for (size_t k = all.size(); k-- > 0;)  // (from the end: the lines before stay where they are)
                                                                     if (int u = 0, l = 0; upgradeOf(all[k].name, u, l) && u == id) now = mp::withoutSection(now, all[k]);
                                                                 apply(gModPage.ini, title, now);
                                                             })};
                showMenu(at, std::move(items), title);
            });
            if (!open_.count(key)) continue;
            for (const auto* s : of[id]) {
                int level = 0, i = 0;
                upgradeOf(s->name, i, level);
                const draw::Rect r{x0 + scale(26), y, x0 + w, y + scale(32)};
                Flow f{r.left, r.left, r.right, y};
                seen(s->line, y);
                word(f, tr(L"Level"));
                Num num;
                num.now = level, num.max = 255;
                std::set<int> taken;
                for (const auto* o : of[id])
                    if (int i2 = 0, l2 = 0; o != s && upgradeOf(o->name, i2, l2)) taken.insert(l2);
                numberChip(f, num, tr(L"Level"), [this, s = *s, id, title, taken, level](const std::string& was, std::optional<long long> v) {
                    if (!v) return;
                    if (taken.count(int(*v))) {
                        if (!wheel_) return setMessage(tr(L"This upgrade has the level already"));
                        const int by = *v > level ? 1 : -1;  // (the wheel goes past it)
                        while (taken.count(int(*v))) *v += by;
                        if (*v < 0 || *v > 255) return;
                    }
                    apply(was, title, mp::withSectionName(was, s, "upgrade." + std::to_string(id) + ".level." + std::to_string(*v)));
                }, L"");
                sectionButtons(r, *s, title);
                hits_->push_back({r, nullptr, L"", nullptr, sectionMenu(*s, title, -1, "", upgradeName(id, freeLevel(taken, level)))});
                y = body(x0 + scale(26), r.bottom, w - scale(26), *s, title) + scale(6);
            }
            Flow f{x0 + scale(26), x0 + scale(26), x0 + w, y};
            std::set<int> have;
            for (const auto* o : of[id])
                if (int i = 0, l = 0; upgradeOf(o->name, i, l)) have.insert(l);
            y = addButton(f.left, y, tr(L"Add level"), [this, id, title, have, last = *of[id].back()] {
                int i = 0, level = 0;
                upgradeOf(last.name, i, level);
                std::string units = "0";
                for (const auto& l : last.lines)
                    if (l.key == "units") units = l.value;
                apply(gModPage.ini, title, mp::withNewSection(gModPage.ini, upgradeName(id, freeLevel(have, level)), {{"units", units}}, last.line));
            });
        }
        return addButton(x0, y + scale(8), tr(L"Add upgrade"), [this](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::string id;
            std::set<std::string> units;
            if (!modSettingPick(*v_, at, tr(L"Upgrade"), ::entryItems("upgrades"), "", id) || !modSettingPickMore(*v_, at, tr(L"Units"), ::entryItems("units"), units) || units.empty()) return;
            open_.insert("u" + id);
            apply(was, entryText("upgrades", std::stoi(id)), mp::withNewSection(was, "upgrade." + id + ".level.1", {{"units", numbersOf(units)}}));
        });
    }
    int auras(int x0, int y, int w) {
        int n = 0;
        for (const auto& s : sections()) {
            if (s.name != "aura") continue;
            const std::string key = "a" + std::to_string(n++);
            std::vector<int> units;
            std::wstring what;
            for (const auto& l : s.lines) {
                if (l.key == "source_unit")
                    for (const std::string& t : modset::parts(l.value))
                        if (const int u = modset::numberOf(t); u >= 0) units.push_back(u);
                for (const modset::Key& k : modset::keysOf("aura"))
                    if (l.key == k.key && k.kind != modset::Kind::Units && k.kind != modset::Kind::Radius && k.kind != modset::Kind::Players && l.key.find("condition") == l.key.npos) what += (what.empty() ? L"" : L", ") + std::wstring(tr(k.name));
            }
            const std::wstring title = units.empty() ? tr(L"Aura") : entryText("units", units[0]);
            y = head(x0, y, w, key, title, units.empty() ? draw::Image{} : modSettingPicture("units", units[0]), "", {}, what, sectionMenu(s, title, units.empty() ? -1 : units[0], "units"));
            if (!open_.count(key)) continue;
            sectionButtons({x0 + scale(26), y, x0 + w, y + scale(32)}, s, title);
            y = body(x0 + scale(26), y, w - scale(26), s, title) + scale(6);
        }
        return addButton(x0, y + scale(8), tr(L"Add aura"), [this, n](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::set<std::string> units;
            if (!modSettingPickMore(*v_, at, tr(L"From units"), ::entryItems("units"), units) || units.empty()) return;
            open_.insert("a" + std::to_string(n));
            apply(was, tr(L"Add aura"), mp::withNewSection(was, "aura", {{"source_unit", numbersOf(units)}, {"radius", "bw_circle 128"}, {"affected_players", "13"}}));
        });
    }
    int tooltips(int x0, int y, int w) {
        static const std::vector<std::pair<std::string, const wchar_t*>> kinds = {{"status_screen.weapon", L"Weapon"}, {"status_screen.armor", L"Armor"}, {"status_screen.shields", L"Shields"}, {"status_screen.special", L"Special"}};
        const auto nameOf = [](const std::string& s) -> std::wstring {
            for (const auto& [id, t] : kinds)
                if (s.starts_with(id)) return tr(t);
            return widen(s);
        };
        int n = 0;
        for (const auto& s : sections()) {
            if (!s.name.starts_with("status_screen")) continue;
            const std::string key = "t" + std::to_string(n++);
            std::vector<int> ids;
            std::wstring text;
            const char* dat = "units";
            for (const auto& l : s.lines) {
                if (const int t = l.key == "text" ? modset::textOf(l.value) : 0) text = statString(t);
                else if (l.key == "text") text = modset::textOf(l.value) ? statString(modset::textOf(l.value)) : widen(l.value);
                if (l.key != "units" && l.key != "weapons") continue;
                dat = l.key == "weapons" ? "weapons" : "units";
                for (const std::string& t : modset::parts(l.value))
                    if (const int u = modset::numberOf(t); u >= 0) ids.push_back(u);
            }
            y = head(x0, y, w, key, nameOf(s.name), {}, dat, ids, text, sectionMenu(s, nameOf(s.name), ids.empty() ? -1 : ids[0], dat));
            if (!open_.count(key)) continue;
            sectionButtons({x0 + scale(26), y, x0 + w, y + scale(32)}, s, nameOf(s.name));
            y = body(x0 + scale(26), y, w - scale(26), s, nameOf(s.name)) + scale(6);
        }
        return addButton(x0, y + scale(8), tr(L"Add tooltip"), [this, n](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::vector<ListPickItem> items;
            for (const auto& [id, t] : kinds) items.push_back({tr(t), L"", id});
            std::string kind;
            if (!modSettingPick(*v_, at, tr(L"Tooltip"), items, "", kind)) return;
            const auto text = askText(at, tr(L"Text"), "", [kind](const std::string& t) { return mp::lineProblemOf(kind, "text", t); }, true, modset::tooltipItems());
            if (!text || text->empty()) return;
            open_.insert("t" + std::to_string(n));
            apply(was, tr(L"Add tooltip"), mp::withNewSection(was, kind, {{"text", *text}}));
        });
    }
    // What the page says to a test: the segment and the lists that are open.
    std::string state() const {
        std::string s = " page=" + std::to_string(page_) + " open=";
        for (const std::string& k : open_) s += k + ",";
        return s;
    }

private:
    struct Flow {  // the controls of a row, from the left; what does not fit goes on in the next line
        int x, left, right, y;
    };
    draw::View* v_ = nullptr;
    draw::Canvas* c_ = nullptr;
    draw::Point mouse_{-1, -1};
    std::vector<Hit>* hits_ = nullptr;
    int page_ = 0;
    std::set<std::string> open_;
    int goLine_ = -1;    // the line that show() looks for
    bool wheel_ = false;  // a step of the wheel or of the arrows: steps one after the other are one undo step
    std::string read_;  // the text that the sections below are of
    std::vector<mp::SettingSection> sections_;

    static bool isOn(const std::string& v) { return v == "true" || v == "True" || v == "1" || v == "y" || v == "Y"; }
    static std::string numbersOf(const std::set<std::string>& picked) {
        std::set<int> n;
        for (const std::string& p : picked) n.insert(modset::numberOf(p));
        return modset::withNumbers("", n);
    }
    static bool upgradeOf(const std::string& name, int& id, int& level) {
        const auto p = modset::parts(name, '.');
        if (p.size() != 4 || p[0] != "upgrade" || p[2] != "level") return false;
        id = modset::numberOf(p[1]), level = modset::numberOf(p[3]);
        return id >= 0 && level >= 0;
    }
    // mtl stops the game when a section does not have it.
    static bool needed(const std::string& section, const std::string& key) {
        return key == "source_unit" || key == "radius" || key == "affected_players" || key == "text" || (key == "units" && section.starts_with("upgrade"));
    }
    static std::optional<mp::SettingSection> lastSection(const std::string& ini, const std::string& name) {
        std::optional<mp::SettingSection> out;
        for (auto& s : mp::sections(ini))
            if (s.name == name) out = std::move(s);
        return out;
    }
    const std::vector<mp::SettingSection>& sections() {
        if (read_ != gModPage.ini) read_ = gModPage.ini, sections_ = mp::sections(read_);
        return sections_;
    }
    bool over(draw::Rect r) const { return r.contains(mouse_); }
    void hit(draw::Rect r, std::function<void()> click, const std::wstring& tip = L"") { hits_->push_back({r, std::move(click), tip}); }
    // A change of the text `was`, which the page showed when the control was selected.
    void apply(std::string was, const std::wstring& step, const std::string& now) {  // (a copy: `was` can be the page's own text, which the refresh replaces)
        modPageRefresh();
        if (gModPage.ini != was) setMessage(tr(L"Another program changed the settings. Try again."));
        else modPageEdit(step, now, wheel_);
        v_->invalidate();
    }
    // A text in a box under `at`; nothing: canceled, or `problem` says what is wrong with it.
    // `inserts`: what Insert value offers.
    std::optional<std::string> askText(draw::Rect at, const std::wstring& title, const std::string& now, const std::function<std::string(const std::string&)>& problem, bool lines = false, std::vector<ListPickItem> inserts = {}) {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = title, spec.initial = now, spec.inserts = std::move(inserts);
        lines = lines && now.find("\\\\") == std::string::npos;  // (a \n of the file is a line in the box)
        if (lines) {
            spec.code = true, spec.rows = 4;
            for (size_t k = 0; (k = spec.initial.find("\\n", k)) != std::string::npos; ++k) spec.initial.replace(k, 2, "\n");
        }
        const auto fileText = [lines](std::string v) {
            std::erase(v, '\r');
            while (!lines && !v.empty() && v.back() == '\n') v.pop_back();
            std::string out;
            for (const char ch : v) out += ch == '\n' ? lines ? "\\n" : " " : std::string(1, ch);
            return modset::trimmed(out);
        };
        spec.problem = [fileText, problem](const std::string& t) {
            const std::string out = fileText(t);
            return out.empty() ? std::wstring() : widen(problem(out));
        };
        std::string v;
        if (!shellEditValue(*v_, at, spec, v)) return std::nullopt;
        return fileText(v);
    }
    // A number in a box; none: canceled. No text: the value goes (`clear`).
    struct Num {
        long long now = 0, min = 0, max = 0x7FFFFFFF;
        modset::Shown shown;
        bool set = true;     // (false: `now` is what the game has with no value)
        bool clear = false;
    };
    std::optional<std::optional<long long>> askNumber(draw::Rect at, const std::wstring& title, const Num& n) {
        const std::string now = n.set ? narrow(n.shown.text(n.now)) : "";
        const std::wstring unit = *n.shown.unit ? L" (" + std::wstring(tr(n.shown.unit)) + L")" : L"";
        const auto v = askText(at, title + unit, now, [n](const std::string& t) -> std::string {
            const auto v = n.shown.read(t);
            if (!v) return narrow(tr(L"Type a number"));
            return *v < n.min || *v > n.max ? narrow(tr(L"Use value from ")) + narrow(n.shown.text(n.min)) + narrow(tr(L" to ")) + narrow(n.shown.text(n.max)) : "";
        });
        if (!v || *v == now || (v->empty() && !n.clear)) return std::nullopt;  // (the same text: the stored number stays, also one between two shown ones)
        return v->empty() ? std::optional<long long>() : n.shown.read(*v);
    }
    std::optional<std::string> ask(draw::Rect at, const std::wstring& title, const std::string& now, const std::string& section, const std::string& key, bool lines = false) {
        return askText(at, title, now, [&](const std::string& t) { return mp::lineProblemOf(section, key, t); }, lines);
    }

    // --- The controls ---
    static Flow flow(int x0, int y, int w) { return {controlLeft(x0), controlLeft(x0), x0 + w - scale(30), y}; }
    draw::Rect place(Flow& f, int w) {
        w = std::min(w, f.right - f.left);
        if (f.x > f.left && f.x + w > f.right) f.x = f.left, f.y += scale(32);
        const draw::Rect r{f.x, f.y + scale(3), f.x + w, f.y + scale(29)};
        f.x = r.right + scale(6);
        return r;
    }
    void chip(Flow& f, const std::wstring& text, std::function<void(draw::Rect)> click, const std::wstring& tip, bool dim = false, bool bad = false) {
        const draw::Rect r = place(f, std::max(scale(30), c_->measure(text) + scale(16)));
        kitpaint::drawChipFace(*c_, r, over(r), false, bad);
        c_->text({r.left + scale(4), r.top, r.right - scale(4), r.bottom}, text, bad ? kTrigRed : dim ? kDim : kTrigBlue, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        hit(r, [click = std::move(click), r] { click(r); }, tip);
    }
    draw::Rect word(Flow& f, const std::wstring& text) {
        if (text.empty()) return {};
        const draw::Rect r = place(f, c_->measure(text) + scale(2));
        c_->text(r, text, kDim, draw::kLeft | draw::kMiddle);
        return r;
    }
    // One of a list: a click opens the list, the wheel goes through it.
    struct Choice {
        std::wstring title;
        std::function<std::vector<ListPickItem>()> items;
        std::string now;
        std::function<void(const std::string&, const std::string&)> set;  // (the file's text, the item's value)
        std::function<std::vector<ListPickItem>()> steps = nullptr;       // what the wheel goes through (none: the items)
    };
    using Menu = std::function<void(draw::Point)>;
    void stepped(const std::function<void()>& change) { wheel_ = true, change(), wheel_ = false; }
    std::function<void(int)> stepOf(const Choice& c) {
        return [this, c](int d) {
            const std::vector<ListPickItem> all = c.steps ? c.steps() : c.items();
            size_t at = 0;
            while (at < all.size() && all[at].value != c.now) ++at;
            if (at == all.size() || (d > 0 ? at == 0 : at + 1 == all.size())) return;  // (away from the user: the one before)
            stepped([&] { c.set(gModPage.ini, all[d > 0 ? at - 1 : at + 1].value); });
        };
    }
    // `dat`, `id`: the entry that it shows. `remove`: under the mouse a button takes it away.
    void choice(Flow& f, const std::wstring& text, const Choice& c, const std::wstring& tip, const std::string& dat = "", int id = -1, std::function<void()> remove = nullptr, Menu menu = nullptr, bool dim = false) {
        const draw::Image img = dat.empty() || id < 0 ? draw::Image{} : modSettingPicture(dat, id);
        const int pic = img ? scale(26) : 0;
        const draw::Rect r = place(f, std::max(scale(30), c_->measure(text) + scale(16) + pic));
        kitpaint::drawChipFace(*c_, r, over(r));
        if (img) c_->fitted(img, {r.left + scale(3), r.top + scale(1), r.left + scale(27), r.bottom - scale(1)});
        c_->text({r.left + scale(4) + pic, r.top, r.right - scale(4), r.bottom}, text, dim ? kDim : kTrigBlue, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        if (remove) closeButton(r, std::move(remove), tr(L"Remove"));
        hit(r, [this, c, r] {
            const std::string was = gModPage.ini;
            std::string v;
            if (modSettingPick(*v_, r, c.title, c.items(), c.now, v) && v != c.now) c.set(was, v);
        }, tip);
        hits_->back().step = stepOf(c);
        hits_->back().menu = menu ? std::move(menu) : dat.empty() || id < 0 ? nullptr : entryMenu(dat, id);
    }
    void closeButton(draw::Rect r, std::function<void()> remove, const std::wstring& tip) {
        if (!over(r)) return;
        const draw::Rect x{r.right - scale(14), r.top, r.right, r.top + scale(14)};
        c_->fill(x, kCtl);
        kitpaint::drawGlyph(*c_, x, UiIcon::Close, over(x) ? kTrigRed : kText, 10);
        hit(x, std::move(remove), tip);
        hits_->back().hover = true;
    }
    // A number: typed in a box, stepped by the wheel and by the arrows under the mouse. `instead`: a text for a value that is not there.
    void numberChip(Flow& f, const Num& n, const std::wstring& title, std::function<void(const std::string&, std::optional<long long>)> put, const std::wstring& tip, const std::wstring& instead = L"", Menu menu = nullptr) {
        const std::wstring unit = *n.shown.unit && instead.empty() ? tr(n.shown.unit) : std::wstring(), text = !instead.empty() ? instead : n.shown.text(n.now) + (unit == L"%" ? unit : L"");
        const draw::Rect r = place(f, std::max(scale(48), c_->measure(text) + scale(36)));
        kitpaint::drawChipFace(*c_, r, over(r));
        c_->text({r.left + scale(18), r.top, r.right - scale(18), r.bottom}, text, n.set ? kTrigBlue : kDim, draw::kCenter | draw::kMiddle);
        std::function<void(int)> step;
        if (instead.empty())
            step = [this, n, put](int d) {
                const long long v = std::clamp(n.now + d * n.shown.by, std::min(n.min, n.now), std::max(n.max, n.now));
                if (v != n.now) stepped([&] { put(gModPage.ini, v); });
            };
        if (step && over(r)) {
            draw::Rect up, down;
            kitpaint::numberArrowHalves(r, up, down);
            kitpaint::drawNumberArrows(*c_, r, true, over(up), over(down));
            hit(up, [step] { step(1); }, tip), hits_->back().hover = true;
            hit(down, [step] { step(-1); }, tip), hits_->back().hover = true;
        }
        hit(r, [this, n, title, put, r] {
            const std::string was = gModPage.ini;
            if (const auto v = askNumber(r, title, n)) put(was, *v);
        }, tip);
        hits_->back().step = std::move(step), hits_->back().menu = std::move(menu);
        if (!unit.empty() && unit != L"%") word(f, unit);
    }

public:  // (the page's own rows have them too)
    // --- The menus of the right button ---
    static stardraft::kit::MenuItem menuItem(const std::wstring& label, UiIcon icon, std::function<void()> run, bool enabled = true) {
        stardraft::kit::MenuItem m;
        m.label = label, m.icon = int(icon), m.enabled = enabled, m.run = std::move(run);
        return m;
    }
    static stardraft::kit::MenuItem menuLine() {
        stardraft::kit::MenuItem m;
        m.separator = true;
        return m;
    }
    void showMenu(draw::Point at, std::vector<stardraft::kit::MenuItem> items, const std::wstring& on) {
        for (auto& m : items)
            if (m.run) m.run = [run = m.run, was = gModPage.ini] {  // (what it changes is a line of this text)
                modPageRefresh();
                if (gModPage.ini == was) run();
                else setMessage(tr(L"Another program changed the settings. Try again."));
            };
        shellPopupMenuAt(*v_, at, std::move(items), on, {});
    }
    static stardraft::kit::MenuItem openItem(const std::string& dat, int id) {
        return menuItem(tr(dat == "strings" ? L"Open in Strings" : L"Open in Data"), UiIcon::OpenExternal, [dat, id] { dataGoTo(dat, id); });
    }
    Menu entryMenu(const std::string& dat, int id, std::function<void()> remove = nullptr) {
        return [this, dat, id, remove](draw::Point at) {
            std::vector<stardraft::kit::MenuItem> items{openItem(dat, id)};
            if (remove) items.push_back(menuItem(tr(L"Remove"), UiIcon::Remove, remove));
            showMenu(at, std::move(items), dat == "strings" ? statString(id) : entryText(dat, id));
        };
    }
    // The value of a line as text, by its words for the clipboard.
    std::vector<stardraft::kit::MenuItem> textItems(draw::Rect at, const std::string& section, const std::string& key, const std::optional<std::string>& now, const std::wstring& title, std::function<void(const std::string&, const std::string&)> set) {
        const std::string clip = modset::trimmed(shellClipboardText());
        const bool fits = !clip.empty() && clip.find('\n') == clip.npos && mp::lineProblemOf(section, key, clip).empty();
        return {menuItem(tr(L"Edit as text\x2026"), UiIcon::Edit, [this, at, section, key, now, title, set] {
                    const std::string was = gModPage.ini;
                    const auto v = askText(at, title, now.value_or(""), [&](const std::string& t) { return mp::lineProblemOf(section, key, t); }, key == "text", insertsOf(section, key));
                    if (v && !v->empty() && v != now) set(was, *v);
                }),
                menuItem(tr(L"Copy"), UiIcon::Copy, [now] { shellSetClipboardText(now.value_or("")); }, now.has_value()), menuItem(tr(L"Paste"), UiIcon::Paste, [set, clip] { set(gModPage.ini, clip); }, fits)};
    }
    static std::vector<ListPickItem> insertsOf(const std::string& section, const std::string& key) {
        if (section.starts_with("status_screen") && key == "text") return modset::tooltipItems();
        const modset::Key* k = section == "aura" || section.starts_with("upgrade") || section.starts_with("status_screen") ? modset::keyOf(section, key) : nullptr;
        return !k || (k->kind != modset::Kind::Condition && k->kind != modset::Kind::Expression && k->kind != modset::Kind::Color) ? std::vector<ListPickItem>{} : modset::formulaItems(k->kind == modset::Kind::Condition);
    }
    void rowMenu(draw::Rect row, const std::string& section, const std::string& key, const std::optional<std::string>& now, const std::wstring& title, std::function<void(const std::string&)> clear,
                 std::function<void(const std::string&, const std::string&)> set, const std::wstring& clearText) {
        const draw::Rect at{controlLeft(row.left), row.top, row.right, row.bottom};
        hits_->push_back({row, nullptr, L"", nullptr, [=, this](draw::Point p) {
                              auto items = textItems(at, section, key, now, title, set);
                              items.push_back(menuLine());
                              items.push_back(menuItem(clearText, UiIcon::Delete, [clear] { clear(gModPage.ini); }, clear != nullptr));
                              showMenu(p, std::move(items), title);
                          }});
    }
private:
    static std::string upgradeName(int id, int level) { return "upgrade." + std::to_string(id) + ".level." + std::to_string(level); }
    // The next level after `level` that the upgrade does not have (after 255: the first one).
    static int freeLevel(const std::set<int>& have, int level) {
        for (int k = 1; k <= 256; ++k)
            if (!have.count((level + k) % 256) && (level + k) % 256 != level) return (level + k) % 256;
        return level;
    }
    // `copy`: the name of the section that Duplicate makes (none: the same).
    Menu sectionMenu(const mp::SettingSection& s, const std::wstring& title, int id, const std::string& dat, const std::string& copy = "") {
        return [this, s, title, id, dat, copy](draw::Point at) {
            std::vector<stardraft::kit::MenuItem> items;
            if (id >= 0) items = {openItem(dat, id), menuLine()};
            items.push_back(menuItem(tr(L"Duplicate"), UiIcon::Duplicate, [this, s, title, copy] {
                std::vector<std::pair<std::string, std::string>> values;
                for (const auto& l : s.lines) values.push_back({l.key, l.value});
                closeNumbered();
                apply(gModPage.ini, title, mp::withNewSection(gModPage.ini, copy.empty() ? s.name : copy, values, s.line));
            }));
            items.push_back(menuItem(tr(L"Delete"), UiIcon::Delete, [this, s, title] { closeNumbered(), apply(gModPage.ini, title, mp::withoutSection(gModPage.ini, s)); }));
            showMenu(at, std::move(items), title);
        };
    }
    void closeNumbered() { std::erase_if(open_, [](const std::string& k) { return k[0] != 'u'; }); }  // (the numbers of the ones after it change)

    // --- Conditions: a row of chips, "Hit points below 40 and Cloaked". Each change writes only the words of its chip. ---
    using Part = mp::ExprPart;
    using PartKind = mp::ExprPart::Kind;
    struct Condition {
        std::string text;
        std::wstring title;
        std::function<void(const std::string&, const std::string&)> set;
        std::function<void(const std::string&)> clear;  // (none: it must be there)
        std::string section, key;
        Part root;
        Part whole() const {
            Part all;
            all.to = text.size();
            return all;
        }
        std::string problem(const std::string& now) const { return mp::lineProblemOf(section, key, now); }
    };
    using ConditionPtr = std::shared_ptr<const Condition>;
    void put(const ConditionPtr& q, const std::string& was, const std::string& now) {
        if (const std::string bad = q->problem(now); !bad.empty()) return setMessage(widen(bad));
        if (now != q->text) q->set(was, now);
    }
    void condition(Flow& f, const ConditionPtr& q) {
        const Part& root = q->root;
        const bool group = root.kind == PartKind::Group && !root.negated;
        if (group) terms(f, q, root);
        else term(f, q, root, nullptr, 0);
        add(f, tr(L"Add condition"), [this, q, group](draw::Rect at) {
            const std::string was = gModPage.ini;
            if (const std::string t = pickCondition(at); !t.empty()) put(q, was, mp::withTerm(q->text, group ? q->root : q->whole(), t));
        });
    }
    std::string pickCondition(draw::Rect at) {
        std::string v;
        return modSettingPick(*v_, at, tr(L"Condition"), modset::conditionItems(), "", v) ? modset::newCondition(v) : "";
    }
    void terms(Flow& f, const ConditionPtr& q, const Part& g) {
        for (size_t k = 0; k < g.parts.size(); ++k) {
            if (k)
                choice(f, tr(g.word == "&&" ? L"and" : L"or"),
                       {q->title, [] { return std::vector<ListPickItem>{{tr(L"and"), L"", "&&"}, {tr(L"or"), L"", "||"}}; }, g.word,
                        [this, q, &g](const std::string& was, const std::string& v) { put(q, was, mp::withJoin(q->text, g, v == "&&")); }}, L"");
            term(f, q, g.parts[k], &g, k);
        }
    }
    void term(Flow& f, const ConditionPtr& q, const Part& a, const Part* parent, size_t k) {
        std::function<void()> remove;
        if (parent) remove = [this, q, parent, k] { put(q, gModPage.ini, mp::withoutTerm(q->text, *parent, k)); };
        else if (q->clear) remove = [q] { q->clear(gModPage.ini); };
        const Menu menu = termMenu(q, a, parent, remove);
        const auto quiet = [&](const std::wstring& t) {
            const draw::Rect r = word(f, t);
            hits_->push_back({r, nullptr, L"", nullptr, menu});
        };
        const std::wstring text = widen(a.of(q->text));
        if (a.negated && a.kind != PartKind::Flag) {
            chip(f, tr(L"not"), [this, q, &a](draw::Rect) { put(q, gModPage.ini, mp::withNegated(q->text, a, false)); }, tr(L"Remove"));
            hits_->back().menu = menu;
        }
        switch (a.kind) {
        case PartKind::Group:
            quiet(L"(");
            terms(f, q, a);
            quiet(L")");
            break;
        case PartKind::Flag: {
            const modset::Word* w = modset::wordOf(a.word);
            choice(f, w ? tr(a.negated ? w->no : w->name) : text, termChoice(q, a, (a.negated ? "!" : "") + a.word), text, "", -1, remove, menu);
            arguments(f, q, a, menu);
            break;
        }
        case PartKind::Compare: {
            const Part &x = a.parts[0], &y = a.parts[1];
            const modset::Word *left = x.kind == PartKind::Word ? modset::wordOf(x.word) : nullptr, *right = y.kind == PartKind::Word ? modset::wordOf(y.word) : nullptr;
            const modset::Is is = left ? left->is : right ? right->is : modset::Is::Number;
            if (left) {
                choice(f, tr(left->name), termChoice(q, a, x.word), text, "", -1, remove, menu);
                arguments(f, q, x, menu);
            } else {
                operand(f, q, x, is, menu);
            }
            const auto signs = [is, now = a.word] {
                std::vector<ListPickItem> items;
                const bool numbers = !modset::isEntry(is) && is != modset::Is::Player && is != modset::Is::Tileset;
                for (const auto& [id, name] : modset::comparisons())
                    if (numbers || now == id || std::string(id) == "==" || std::string(id) == "!=") items.push_back({tr(name), L"", id});
                return items;
            };
            std::wstring sign;
            for (const auto& [id, name] : modset::comparisons())
                if (a.word == id) sign = tr(name);
            choice(f, sign, {q->title, signs, a.word, [this, q, &a](const std::string& was, const std::string& v) { put(q, was, mp::withPartWord(q->text, a, v)); }}, L"", "", -1, nullptr, menu);
            operand(f, q, y, is, menu);
            break;
        }
        default: formula(f, q, a, menu, true); break;
        }
    }
    void formula(Flow& f, const ConditionPtr& q, const Part& a, const Menu& menu, bool condition) {
        chip(f, widen(a.of(q->text)), [this, q, &a, condition](draw::Rect at) {
            const std::string was = gModPage.ini;
            const auto v = askText(at, q->title, a.of(q->text), [&](const std::string& t) { return q->problem(mp::withPart(q->text, a, t)); }, false, modset::formulaItems(condition));
            if (v && !v->empty()) put(q, was, mp::withPart(q->text, a, *v));
        }, tr(L"Formula"));
        hits_->back().menu = menu;
    }
    // The first chip of a condition: another condition in its place. One of the same kind keeps the values beside it.
    Choice termChoice(const ConditionPtr& q, const Part& a, const std::string& now) {
        const auto items = [now] {
            auto all = modset::conditionItems();
            if (std::none_of(all.begin(), all.end(), [&](const ListPickItem& i) { return i.value == now; })) all.insert(all.begin(), {widen(now), L"", now});
            return all;
        };
        const bool number = a.kind == PartKind::Compare;
        const auto like = [number, now](const std::string& item) {  // (what keeps the rest)
            const modset::Word *w = modset::wordOf(item.substr(item.starts_with('!') ? 1 : 0)), *old = modset::wordOf(now.substr(now.starts_with('!') ? 1 : 0));
            return w && old && !w->no == number && w->is == old->is && w->args == old->args;
        };
        return {q->title, items, now,
                [this, q, &a, like, number](const std::string& was, const std::string& item) {
                    const Part& w = number ? a.parts[0] : a;
                    const std::string id = item.substr(item.starts_with('!') ? 1 : 0);
                    if (!like(item)) return put(q, was, mp::withPart(q->text, a, modset::newCondition(item)));
                    if (!number && id == a.word) return put(q, was, mp::withNegated(q->text, a, item.starts_with('!')));
                    const std::string values = q->text.substr(w.wordFrom + w.word.size(), w.wordTo - w.wordFrom - w.word.size());
                    put(q, was, mp::withPart(q->text, w, (item.starts_with('!') ? "!" : "") + id + values));
                },
                [items, like] {
                    auto all = items();
                    std::erase_if(all, [&](const ListPickItem& i) { return !like(i.value); });
                    return all;
                }};
    }
    void arguments(Flow& f, const ConditionPtr& q, const Part& w, const Menu& menu) {
        const modset::Word* known = modset::wordOf(w.word);
        for (const bool player : {false, true})  // (what it is, then whose)
            for (size_t k = 0; k < w.parts.size(); ++k) {
                const modset::Is is = known && k < known->args.size() ? known->args[k] : modset::Is::Number;
                if ((is == modset::Is::Player) == player) operand(f, q, w.parts[k], is, menu, player);
            }
    }
    static std::vector<ListPickItem> playerItems(bool owner) {
        std::vector<ListPickItem> items;
        if (owner) items.push_back({tr(L"Owner"), L"", "player"});
        for (int p = 0; p < 12; ++p) items.push_back({modset::playerName(p), L"", std::to_string(p)});
        return items;
    }
    // A number beside a comparison, or a word's value. `owner`: the player can be the unit's own.
    void operand(Flow& f, const ConditionPtr& q, const Part& a, modset::Is is, const Menu& menu, bool owner = false) {
        const auto set = [this, q, &a](const std::string& was, const std::string& v) { put(q, was, mp::withPart(q->text, a, v)); };
        if (owner && a.kind == PartKind::Word && a.word == "player") return choice(f, tr(L"Owner"), {tr(L"Player"), [] { return playerItems(true); }, "player", set}, L"", "", -1, nullptr, menu);
        if (a.kind == PartKind::Word)
            if (const modset::Word* w = modset::wordOf(a.word)) {
                choice(f, tr(w->name), {q->title, [] {
                    auto items = modset::formulaItems(false);
                    for (auto& i : items) i.value = i.value.substr(0, i.value.find('('));
                    return items;
                }, a.word, [set](const std::string& was, const std::string& v) { set(was, modset::wordText(*modset::wordOf(v))); }}, widen(a.of(q->text)), "", -1, nullptr, menu);
                return arguments(f, q, a, menu);
            }
        if (a.kind != PartKind::Number) return formula(f, q, a, menu, false);
        const std::string now = std::to_string(a.number);
        const std::wstring raw = widen(a.of(q->text));
        if (modset::isEntry(is) && a.number >= 0 && a.number <= 0xFFFF) {
            const std::string dat = modset::datOf(is);
            return choice(f, entryText(dat, int(a.number)), {q->title, [dat] { return ::entryItems(dat); }, now, set}, raw, dat, int(a.number), nullptr, menu);
        }
        if (is == modset::Is::Player && a.number >= 0 && a.number < 12) return choice(f, modset::playerName(int(a.number)), {tr(L"Player"), [owner] { return playerItems(owner); }, now, set}, L"", "", -1, nullptr, menu);
        if (is == modset::Is::Tileset && a.number >= 0 && a.number < 8) {
            const auto items = [] {
                std::vector<ListPickItem> all;
                for (const wchar_t* n : {L"Badlands", L"Space Platform", L"Installation", L"Ashworld", L"Jungle", L"Desert", L"Ice", L"Twilight"}) all.push_back({tr(n), L"", std::to_string(all.size())});
                return all;
            };
            return choice(f, items()[size_t(a.number)].label, {tr(L"Tileset"), items, now, set}, L"", "", -1, nullptr, menu);
        }
        Num n;
        n.now = a.number, n.min = std::min(0LL, a.number), n.max = std::max(is == modset::Is::Percent ? 100LL : 0x7FFFFFFFLL, a.number);
        n.shown = is == modset::Is::Points ? modset::pointsNumber() : is == modset::Is::Percent ? modset::percentNumber() : is == modset::Is::Frames ? modset::secondsNumber() : modset::plainNumber();
        numberChip(f, n, q->title, [set](const std::string& was, std::optional<long long> v) {
            if (v) set(was, std::to_string(*v));
        }, raw, L"", menu);
    }
    // The first entry that a condition is about (unit type, upgrade).
    static std::optional<std::pair<std::string, int>> entryOf(const Part& a) {
        const Part& w = a.kind == PartKind::Compare ? a.parts[0] : a;
        const modset::Word* known = w.kind == PartKind::Word || w.kind == PartKind::Flag ? modset::wordOf(w.word) : nullptr;
        if (!known) return std::nullopt;
        for (size_t k = 0; k < known->args.size() && k < w.parts.size(); ++k)
            if (modset::isEntry(known->args[k]) && w.parts[k].kind == PartKind::Number) return std::pair(std::string(modset::datOf(known->args[k])), int(w.parts[k].number));
        if (a.kind == PartKind::Compare && modset::isEntry(known->is) && a.parts[1].kind == PartKind::Number) return std::pair(std::string(modset::datOf(known->is)), int(a.parts[1].number));
        return std::nullopt;
    }
    Menu termMenu(const ConditionPtr& q, const Part& a, const Part* parent, std::function<void()> remove) {
        return [this, q, &a, parent, remove](draw::Point p) {
            std::vector<stardraft::kit::MenuItem> items;
            if (const auto e = entryOf(a); e && e->second >= 0 && e->second < datEntries(e->first)) items = {openItem(e->first, e->second), menuLine()};
            const draw::Rect at{p.x, p.y, p.x, p.y};
            const auto more = [this, q, &a, parent, at](bool all) {
                return [this, q, &a, parent, at, all] {
                    const std::string was = gModPage.ini, t = pickCondition(at);
                    if (t.empty()) return;
                    if (parent && parent->word == (all ? "&&" : "||")) return put(q, was, mp::withTerm(q->text, *parent, t));
                    put(q, was, !parent && all ? mp::withTerm(q->text, q->whole(), t) : mp::withAlternative(q->text, a, t, all));
                };
            };
            items.push_back(menuItem(tr(L"Add \x201C" L"and\x201D condition\x2026"), UiIcon::Add, more(true)));
            items.push_back(menuItem(tr(L"Add \x201C" L"or\x201D condition\x2026"), UiIcon::Add, more(false)));
            items.push_back(menuItem(tr(L"Reverse condition"), UiIcon::Replace, [this, q, &a] { put(q, gModPage.ini, mp::withNegated(q->text, a, !a.negated)); }, a.kind != PartKind::Text));
            items.push_back(menuLine());
            for (auto& i : textItems(at, q->section, q->key, q->text, q->title, q->set)) items.push_back(std::move(i));
            items.push_back(menuLine());
            items.push_back(menuItem(tr(L"Delete"), UiIcon::Delete, remove, remove != nullptr));
            showMenu(p, std::move(items), q->title);
        };
    }

    // --- The numbers of upgrades and auras ---
    // The range that the plugin takes of a value, and its unit. In an aura the number is added to what the unit has.
    static Num effectNumber(const std::string& section, const std::string& key) {
        Num n;
        const bool aura = section == "aura", regen = key.ends_with("_regen");
        if (regen) n.shown = modset::regenNumber(), n.min = -0x7FFFFFFF;
        else n.max = 255, n.min = aura ? -255 : key == "larva_timer" || key == "creep_spread_timer" ? -1 : 0;
        return n;
    }
    static Num effectNow(const std::string& section, const std::string& key, long long now) {
        Num n = effectNumber(section, key);
        n.now = now, n.min = std::min(n.min, now), n.max = std::max(n.max, now);
        return n;
    }
    void effect(Flow& f, const std::string& section, const mp::SettingLine& l, const std::wstring& label, std::function<void(const std::string&, const std::string&)> set) {
        const auto a = mp::numberParts(l.value);
        if (!a || a->kind != PartKind::Number) return textChip(f, l, section, label);
        numberChip(f, effectNow(section, l.key, a->number), label, [set](const std::string& was, std::optional<long long> v) {
            if (v) set(was, std::to_string(*v));
        }, widen(l.key + " = " + l.value));
        if (l.key.ends_with("cooldown") && l.key != "unload_cooldown" && a->number > 0) word(f, modset::decimalText(stardraft::secondsOfFrames(double(a->number)), 2) + tr(L" s"));
    }
    // "(16, 252, 24)": each part a number, or a formula.
    void colorParts(Flow& f, const mp::SettingLine& l, const std::string& section, const std::wstring& label, std::function<void(const std::string&, const std::string&)> set) {
        std::vector<std::string> all = modset::parts(l.value.substr(1, l.value.size() - 2));
        if (!all.empty() && all.back().empty()) all.pop_back();
        static const wchar_t* const letters[3] = {L"R", L"G", L"B"};
        for (size_t k = 0; k < all.size(); ++k) {
            const auto write = [set, all, k](const std::string& was, const std::string& v) {
                auto p = all;
                p[k] = v;
                set(was, "(" + modset::joined(p) + ")");
            };
            if (all.size() == 3) word(f, letters[k]);
            const auto a = mp::numberParts(all[k]);
            if (a && a->kind == PartKind::Number) {
                Num n;
                n.now = a->number, n.min = std::min(0LL, a->number), n.max = std::max(255LL, a->number), n.shown.by = all.size() == 3 ? 4 : 1;
                numberChip(f, n, label, [write](const std::string& was, std::optional<long long> v) {
                    if (v) write(was, std::to_string(*v));
                }, all.size() == 3 ? L"" : tr(L"Palette color"));
                continue;
            }
            chip(f, widen(all[k]), [this, l, section, label, write, now = all[k]](draw::Rect at) {
                const std::string was = gModPage.ini;
                const auto v = askText(at, label, now, [](const std::string& t) { return mp::lineProblemOf("upgrade.0.level.0", "hp_regen", t); }, false, modset::formulaItems(false));
                if (v && !v->empty() && *v != now) write(was, *v);
            }, tr(L"Formula"));
        }
    }
    // The shades of each player color, as a palette's value.
    static std::vector<ListPickItem> paletteItems() {
        std::vector<ListPickItem> out;
        const UnitSprites& s = dataSprites();
        for (int row = 0; row < s.colorRowCount(); ++row) {
            std::vector<std::string> shades;
            for (int i = 8; i < 16; ++i) shades.push_back(std::to_string(s.remapRow(uint8_t(i), row)));
            const std::wstring name = widen(stardraft::Editor::colorIdName(row));
            out.push_back({name == L"Random" ? tr(L"Color ") + std::to_wstring(row) : name, L"", "(" + modset::joined(shades) + ")"});
        }
        return out;
    }
    void textChip(Flow& f, const mp::SettingLine& l, const std::string& section, const std::wstring& title, bool lines = false) {
        chip(f, widen(l.value), [this, l, section, title, lines](draw::Rect at) {
            const std::string was = gModPage.ini;
            if (const auto v = askText(at, title, l.value, [&](const std::string& t) { return mp::lineProblemOf(section, l.key, t); }, lines, insertsOf(section, l.key)); v && v->empty() && needed(section, l.key)) setMessage(tr(L"A value is needed"));
            else if (v && *v != l.value) apply(was, title, v->empty() ? mp::withoutLine(was, l.line) : mp::withLineValue(was, l.line, *v));
        }, widen(l.key), false, !mp::lineProblemOf(section, l.key, l.value).empty());
    }
    // An entry of the game: its picture, else its name. Under the mouse: a button takes it off (`remove`).
    void tile(Flow& f, const std::string& dat, int id, std::function<void(draw::Rect)> click, std::function<void()> remove) {
        const std::wstring text = entryText(dat, id);
        const draw::Image img = modSettingPicture(dat, id);
        const draw::Rect r = place(f, img ? scale(34) : c_->measure(text) + scale(16));
        const bool hot = over(r);
        kitpaint::drawChipFace(*c_, r, hot);
        if (img) c_->fitted(img, {r.left + scale(2), r.top + scale(1), r.right - scale(2), r.bottom - scale(1)});
        else c_->text({r.left + scale(4), r.top, r.right - scale(4), r.bottom}, text, kTrigBlue, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        if (remove) closeButton(r, remove, tr(L"Remove ") + text);
        hit(r, [click = std::move(click), r] { click(r); }, text);
        hits_->back().menu = entryMenu(dat, id, std::move(remove));
    }
    void add(Flow& f, const std::wstring& tip, std::function<void(draw::Rect)> click) {
        const draw::Rect r = place(f, scale(26));
        kitpaint::drawIconFace(*c_, r, UiIcon::Add, kitpaint::Tone::Normal, false, over(r));
        hit(r, [click = std::move(click), r] { click(r); }, tip);
    }
    int addButton(int x, int y, const std::wstring& text, std::function<void(draw::Rect)> click) {
        const draw::Rect r{x, y, x + c_->measure(text) + scale(24), y + scale(28)};
        kitpaint::drawButtonFace(*c_, r, text, kitpaint::Tone::Normal, over(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hit(r, [click = std::move(click), r] { click(r); });
        return r.bottom + scale(10);
    }
    int addButton(int x, int y, const std::wstring& text, std::function<void()> click) {
        return addButton(x, y, text, std::function<void(draw::Rect)>([click = std::move(click)](draw::Rect) { click(); }));
    }
    void removeButton(draw::Rect row, std::function<void()> click) {
        if (!over(row)) return;
        const draw::Rect r{row.right - scale(28), row.top + scale(3), row.right - scale(2), row.top + scale(29)};
        kitpaint::drawIconFace(*c_, r, UiIcon::Delete, kitpaint::Tone::Danger, false, over(r));
        hit(r, std::move(click), tr(L"Delete"));
        hits_->back().hover = true;
    }
    // A list of entries of `dat` ("units", "weapons"): a click on one or on Add opens the list with checks. At least `least` stay.
    void numbers(Flow& f, const std::string& dat, const std::string& value, const std::wstring& title, size_t least, std::function<void(const std::string&, const std::string&)> set) {
        const std::vector<std::string> all = modset::parts(value);
        const auto edit = [this, dat, value, title, least, set](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::set<std::string> checked;
            for (const std::string& t : modset::parts(value)) checked.insert(std::to_string(modset::numberOf(t)));
            if (!modSettingPickMore(*v_, at, title, ::entryItems(dat), checked) || checked.size() < least) return;
            std::set<int> n;
            for (const std::string& p : checked) n.insert(modset::numberOf(p));
            if (const std::string v = modset::withNumbers(value, n); v != value) set(was, v);
        };
        for (size_t k = 0; k < all.size(); ++k) {
            std::function<void()> remove;
            if (all.size() > least)
                remove = [all, k, set] {
                    std::vector<std::string> rest = all;
                    rest.erase(rest.begin() + std::ptrdiff_t(k));
                    set(gModPage.ini, modset::joined(rest));
                };
            tile(f, dat, modset::numberOf(all[k]), edit, std::move(remove));
        }
        add(f, title, edit);
    }
    // "unit: frames" pairs, in one line or in more.
    void timedUnits(Flow& f, const mp::Setting& s, const std::wstring& title) {
        for (const auto& sec : sections())
            for (const auto& l : sec.lines) {
                if (sec.name != s.section || l.key != s.key) continue;
                if (!mp::valueProblem(s, l.value).empty()) {
                    textChip(f, l, sec.name, title);
                    continue;
                }
                const std::vector<std::string> pairs = modset::parts(l.value);
                for (size_t k = 0; k < pairs.size(); ++k) {
                    const auto two = modset::parts(pairs[k], ':');
                    const auto put = [this, pairs, k, l, title](const std::string& was, const std::string& v) {
                        auto p = pairs;
                        if (v.empty()) p.erase(p.begin() + std::ptrdiff_t(k));
                        else p[k] = v;
                        apply(was, title, p.empty() ? mp::withoutLine(was, l.line) : mp::withLineValue(was, l.line, modset::joined(p)));
                    };
                    if (two.size() < 2) continue;
                    const int n = modset::numberOf(two[1]);
                    if (!k) seen(l.line, f.y);
                    if (f.x > f.left && f.x + scale(150) > f.right) f.x = f.left, f.y += scale(32);  // (a pair stays together)
                    tile(f, "units", modset::numberOf(two[0]), [this, two, put, title](draw::Rect at) {
                        const std::string was = gModPage.ini;
                        std::string u;
                        if (modSettingPick(*v_, at, title, ::entryItems("units"), std::to_string(modset::numberOf(two[0])), u)) put(was, u + ": " + two[1]);
                    }, [put] { put(gModPage.ini, ""); });
                    numberChip(f, frames(n), title, [two, put](const std::string& was, std::optional<long long> v) {
                        if (v) put(was, two[0] + ": " + std::to_string(*v));
                    }, tr(L"Time until the unit dies"));
                    f.x += scale(10);
                }
            }
        add(f, tr(L"Add unit"), [this, title, &s](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::string u;
            if (!modSettingPick(*v_, at, title, ::entryItems("units"), "", u)) return;
            const auto old = mp::value(was, s.section, s.key);
            apply(was, title, mp::withValue(was, s.section, s.key, (old && !old->empty() ? *old + ", " : "") + u + ": 1429"));  // (60 seconds: then its number has the time)
        });
    }
    static Num frames(long long now) {
        Num n;
        n.now = std::max(0LL, now), n.shown = modset::secondsNumber();
        return n;
    }
    // "ground: order, unit: order" (or rclick): what a rally point does on the ground and on a unit.
    void orders(Flow& f, const std::string& value, const std::wstring& title, std::function<void(const std::string&, std::optional<std::string>)> set) {
        std::string at[2];
        for (const std::string& p : modset::parts(value))
            if (const auto two = modset::parts(p, ':'); two.size() == 2) at[two[0] == "unit"] = two[1];
        const std::wstring names[2] = {tr(L"On ground"), tr(L"On unit")};
        for (int k = 0; k < 2; ++k) {
            const int n = modset::numberOf(at[k]);
            word(f, names[k]);
            const auto items = [k] {
                std::vector<ListPickItem> all = ::entryItems("orders");
                if (k) all.insert(all.begin(), {tr(L"Right click"), L"", "rclick"});
                return all;
            };
            choice(f, at[k] == "rclick" ? tr(L"Right click") : n >= 0 ? entryText("orders", n) : tr(L"Default"), {title, items, at[k] == "rclick" ? at[k] : std::to_string(n), [k, at0 = at[0], at1 = at[1], set](const std::string& was, const std::string& v) {
                std::string now[2] = {at0, at1};
                now[k] = v;
                if (now[1 - k].empty()) now[1 - k] = k ? "6" : "rclick";  // (the form has both; 6: Move)
                set(was, "ground: " + now[0] + ", unit: " + now[1]);
            }}, names[k], "orders", n, nullptr, nullptr, n < 0 && at[k] != "rclick");
        }
    }

    // --- The sections that repeat ---
    // The row of a list's item: a click opens or closes it.
    int head(int x0, int y, int w, const std::string& key, const std::wstring& title, draw::Image img, const std::string& dat, const std::vector<int>& ids, const std::wstring& text, Menu menu) {
        const bool open = open_.count(key) > 0;
        const draw::Rect r{x0, y, x0 + w, y + scale(34)};
        kitpaint::drawListRow(*c_, r, false, over(r));
        c_->fill({r.left, r.bottom - 1, r.right, r.bottom}, kBorder);
        kitpaint::drawGlyph(*c_, {r.left, r.top, r.left + scale(20), r.bottom}, open ? UiIcon::ChevronDown : UiIcon::ChevronRight, kDim, 12);
        int x = r.left + scale(26);
        if (img) c_->fitted(img, {x, r.top + scale(3), x + scale(30), r.bottom - scale(3)}), x += scale(38);
        const int mid = r.left + scale(270);
        c_->text({x, r.top, mid - scale(8), r.bottom}, title, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        x = mid;
        for (const int id : ids) {
            const draw::Image one = modSettingPicture(dat, id);
            if (!one) continue;
            if (x + scale(30) > r.right - (text.empty() ? 0 : scale(160))) break;
            c_->fitted(one, {x, r.top + scale(4), x + scale(28), r.bottom - scale(4)});
            x += scale(32);
        }
        if (!text.empty()) c_->text({x + scale(x > mid ? 6 : 0), r.top, r.right - scale(6), r.bottom}, text, kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        hit(r, [this, key] {
            if (!open_.erase(key)) open_.insert(key);
            v_->invalidate();
        });
        hits_->back().menu = std::move(menu);
        return r.bottom;
    }
    void sectionButtons(draw::Rect r, const mp::SettingSection& s, const std::wstring& title) {
        const draw::Rect del{r.right - scale(28), r.top + scale(3), r.right - scale(2), r.top + scale(29)};
        kitpaint::drawIconFace(*c_, del, UiIcon::Delete, kitpaint::Tone::Danger, false, over(del));
        hit(del, [this, s, title] {
            closeNumbered();
            apply(gModPage.ini, title, mp::withoutSection(gModPage.ini, s));
        }, tr(L"Delete"));
    }
    // Every line of a section with its control, then the button that adds a setting.
    int body(int x0, int y, int w, const mp::SettingSection& s, const std::wstring& title) {
        seen(s.line, y);
        for (const mp::SettingLine& l : s.lines) {
            seen(l.line, y);
            const modset::Key* k = modset::keyOf(s.name, l.key);
            const bool bad = !mp::lineProblemOf(s.name, l.key, l.value).empty();
            const std::wstring label = k ? tr(k->name) : widen(l.key);
            Flow f = flow(x0, y, w);
            const bool beside = &l == &s.lines.front() && !s.name.starts_with("upgrade");  // (the section's Delete is in this row)
            if (beside) f.right -= scale(30);
            const int top = y;
            const auto set = [this, l, label](const std::string& was, const std::string& v) { apply(was, label, mp::withLineValue(was, l.line, v)); };
            const modset::Kind kind = !k || bad ? modset::Kind::Text : k->kind;
            switch (kind) {
            case modset::Kind::Units: numbers(f, "units", l.value, label, 1, set); break;
            case modset::Kind::Weapons: numbers(f, "weapons", l.value, label, 1, set); break;
            case modset::Kind::Unit:
                if (const int u = modset::numberOf(l.value); u >= 0) {
                    choice(f, entryText("units", u), {label, [] { return ::entryItems("units"); }, std::to_string(u), set}, widen(l.key), "units", u);
                } else {
                    textChip(f, l, s.name, label);
                }
                break;
            case modset::Kind::Image: image(f, l, label, set); break;
            case modset::Kind::Radius: {
                const bool circle = l.value.starts_with("bw_circle"), square = l.value.starts_with("square");
                const std::string n = modset::trimmed(l.value.substr(circle ? 9 : square ? 6 : 0));
                Num num;
                num.now = std::max(0, modset::numberOf(n)), num.max = 0xFFFF, num.shown.unit = L"px", num.shown.by = 16;
                numberChip(f, num, label, [set, form = std::string(circle ? "bw_circle " : square ? "square " : "")](const std::string& was, std::optional<long long> v) {
                    if (v) set(was, form + std::to_string(*v));
                }, widen(l.key));
                word(f, modset::decimalText(double(num.now) / 32, 1) + tr(L" tiles"));
                for (int k2 = 0; k2 < 2; ++k2) {
                    const draw::Rect r{f.x, f.y + scale(3), f.x + scale(32), f.y + scale(29)};
                    const bool on = circle == (k2 == 0);
                    kitpaint::drawGlyph(*c_, r, k2 ? UiIcon::ShapeSquare : UiIcon::ShapeCircle, kitpaint::drawSegmentFace(*c_, r, !k2, k2 == 1, on, over(r)));
                    if (!on) hit(r, [set, n, k2] { set(gModPage.ini, (k2 ? "square " : "bw_circle ") + n); }, tr(k2 ? L"Square" : L"Circle"));
                    f.x = r.right;
                }
                break;
            }
            case modset::Kind::Players: {
                std::wstring text;
                for (const std::string& t : modset::parts(l.value)) text += (text.empty() ? L"" : L", ") + modset::playerName(modset::numberOf(t));
                chip(f, text, [this, l, label, set](draw::Rect at) {
                    const std::string was = gModPage.ini;
                    if (const auto v = askKind(at, modset::Kind::Players, label, l.value, "", "")) set(was, *v);
                }, widen(l.key));
                break;
            }
            case modset::Kind::States: {
                std::wstring text;
                for (const std::string& t : modset::parts(l.value)) {
                    std::wstring one = widen(t);
                    for (const modset::State& st : modset::states())
                        if (t == st.id) one = tr(st.name);
                    text += (text.empty() ? L"" : L", ") + one;
                }
                chip(f, text.empty() ? tr(L"None") : text, [this, l, label, set](draw::Rect at) {
                    const std::string was = gModPage.ini;
                    if (const auto v = askKind(at, modset::Kind::States, label, l.value, "", "")) set(was, *v);
                }, widen(l.key));
                break;
            }
            case modset::Kind::Color: {
                const auto rgb = modset::parts(l.value.size() > 2 ? l.value.substr(1, l.value.size() - 2) : "");
                int v[3] = {-1, -1, -1};
                for (size_t p = 0; p < 3 && p < rgb.size(); ++p) v[p] = modset::numberOf(rgb[p]);
                if (v[0] >= 0 && v[1] >= 0 && v[2] >= 0) {
                    const draw::Rect r = place(f, scale(30));
                    const auto b = [&](int p) { return uint8_t(std::clamp(v[p], 0, 255)); };
                    c_->roundBox({r.left, r.top + scale(3), r.right, r.bottom - scale(3)}, draw::rgb(b(0), b(1), b(2)), kBorderStrong, float(scale(3)));
                }
                colorParts(f, l, s.name, label, set);
                break;
            }
            case modset::Kind::Palette: {
                const std::string now = "(" + modset::joined(modset::parts(l.value.substr(1, l.value.size() - 2))) + ")";
                std::wstring name = tr(L"Custom");
                for (const ListPickItem& i : paletteItems())
                    if (i.value == now) name = i.label;
                choice(f, name, {label, [] { return paletteItems(); }, now, set}, widen(l.key));
                f.x = f.left, f.y += scale(32);
                colorParts(f, l, s.name, label, set);
                break;
            }
            case modset::Kind::Flag:
                if (const int n = modset::numberOf(l.value); n == 0 || n == 1) {
                    const draw::Rect r{f.left, y, f.left + scale(60), y + scale(30)};
                    kitpaint::drawCheck(*c_, r, L"", n == 1, over(r));
                    hit(r, [set, n] { set(gModPage.ini, n ? "0" : "1"); }, widen(l.key));
                } else {
                    textChip(f, l, s.name, label);
                }
                break;
            case modset::Kind::Long: tooltipText(f, l, s.name, label, set); break;
            case modset::Kind::Condition:
                if (auto root = mp::conditionParts(l.value)) {
                    auto q = std::make_shared<Condition>();
                    q->text = l.value, q->title = label, q->set = set, q->section = s.name, q->key = l.key, q->root = std::move(*root);
                    q->clear = [this, l, label](const std::string& was) { apply(was, label, mp::withoutLine(was, l.line)); };
                    condition(f, q);
                } else {
                    textChip(f, l, s.name, label);
                }
                break;
            case modset::Kind::Expression: effect(f, s.name, l, label, set); break;
            case modset::Kind::Text: textChip(f, l, s.name, label, l.key == "text"); break;
            }
            y = f.y + scale(32);
            const draw::Rect row{x0, top, x0 + w, y};
            c_->text({x0, top, controlLeft(x0) - scale(8), top + scale(32)}, label, kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            const bool must = needed(s.name, l.key);
            if (!must) removeIn(row, l, label, beside);
            rowMenu(row, s.name, l.key, l.value, label, must ? nullptr : std::function<void(const std::string&)>([this, l, label](const std::string& was) { apply(was, label, mp::withoutLine(was, l.line)); }), set, tr(L"Delete"));
        }
        return addSetting(x0, y, s, title);
    }
    // The row's button; `beside`: the section's own button is at the right end of this row.
    void removeIn(draw::Rect row, const mp::SettingLine& l, const std::wstring& label, bool beside) {
        if (beside) row.right -= scale(28);
        removeButton(row, [this, l, label] { apply(gModPage.ini, label, mp::withoutLine(gModPage.ini, l.line)); });
    }
    // A tooltip's text: its own (with values), or one of the game's texts.
    void tooltipText(Flow& f, const mp::SettingLine& l, const std::string& section, const std::wstring& label, std::function<void(const std::string&, const std::string&)> set) {
        const bool game = l.value.starts_with("STAT_TXT:");
        const int t = modset::textOf(l.value);
        const auto items = [] {
            std::vector<ListPickItem> all = ::entryItems("strings");
            const auto& strings = dataExtras().strings;
            for (ListPickItem& i : all) {
                const int at = std::atoi(i.value.c_str()) - 1;
                const std::string key = at < 0 || !strings.mod() ? "" : strings.key(at);
                i.value = !key.empty() && strings.find(key) == at ? "STAT_TXT:" + key : "";
            }
            std::erase_if(all, [](const ListPickItem& i) { return i.value.empty(); });
            return all;
        };
        const Choice texts{tr(L"Game text"), items, t ? "STAT_TXT:" + dataExtras().strings.key(t - 1) : l.value, set};
        for (int k = 0; k < 2; ++k) {
            const std::wstring name = tr(k ? L"Game text" : L"Own text");
            const draw::Rect r{f.x, f.y + scale(3), f.x + c_->measure(name) + scale(20), f.y + scale(29)};
            const bool on = game == (k == 1);
            const draw::Color col = kitpaint::drawSegmentFace(*c_, r, !k, k == 1, on, over(r));
            c_->text(r, name, col, draw::kCenter | draw::kMiddle);
            if (!on)
                hit(r, [this, k, r, set, texts, t] {
                    const std::string was = gModPage.ini;
                    std::string v = k ? "" : t ? modset::ownTextOf(dataExtras().strings.text(t - 1)) : "Text";
                    if (k && !modSettingPick(*v_, r, texts.title, texts.items(), "", v)) return;
                    if (!v.empty()) set(was, v);
                });
            f.x = r.right;
        }
        f.x = f.left, f.y += scale(32);
        if (game && t) choice(f, statString(t), texts, widen(l.value), "strings", t);
        else textChip(f, l, section, label, true);
    }
    void image(Flow& f, const mp::SettingLine& l, const std::wstring& label, std::function<void(const std::string&, const std::string&)> set) {
        const std::string sized = l.value.starts_with("with_dat_size") ? "with_dat_size " : "";
        const int id = modset::numberOf(modset::trimmed(l.value.substr(sized.empty() ? 0 : sized.size() - 1)));
        const Choice c{label, [] { return ::entryItems("images"); }, std::to_string(id), [set, sized](const std::string& was, const std::string& v) { set(was, sized + v); }};
        const draw::Rect r = place(f, scale(34));
        kitpaint::drawChipFace(*c_, r, over(r));
        if (id >= 0 && id < datEntries("images")) {
            c_->pushClip({r.left + 1, r.top + 1, r.right - 1, r.bottom - 1});
            modSettingDrawImage(*c_, id, r);
            c_->popClip();
        }
        choice(f, entryText("images", id), c, widen(l.key), "images", id);
    }
    // The value of a new setting, or of one that a list has.
    std::optional<std::string> askKind(draw::Rect at, modset::Kind kind, const std::wstring& label, const std::string& now, const std::string& section, const std::string& key) {
        std::string one;
        switch (kind) {
        case modset::Kind::Units:
        case modset::Kind::Weapons: {
            std::set<std::string> picked;
            if (!modSettingPickMore(*v_, at, label, ::entryItems(kind == modset::Kind::Units ? "units" : "weapons"), picked) || picked.empty()) return std::nullopt;
            return numbersOf(picked);
        }
        case modset::Kind::Unit:
        case modset::Kind::Image:
            if (!modSettingPick(*v_, at, label, ::entryItems(kind == modset::Kind::Unit ? "units" : "images"), now, one)) return std::nullopt;
            return one;
        case modset::Kind::Flag: return "1";
        case modset::Kind::Color: return "(255, 255, 255)";
        case modset::Kind::Palette:
            if (!modSettingPick(*v_, at, label, paletteItems(), now, one)) return std::nullopt;
            return one;
        case modset::Kind::Condition:
            one = pickCondition(at);
            return one.empty() ? std::nullopt : std::optional(one);
        case modset::Kind::Expression: {
            Num n = effectNumber(section, key);
            n.set = false;
            const auto v = askNumber(at, label, n);
            return v && *v ? std::optional(std::to_string(**v)) : std::nullopt;
        }
        case modset::Kind::Players: {
            std::vector<ListPickItem> items;
            for (const int p : {13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}) items.push_back({modset::playerName(p), L"", std::to_string(p)});
            std::set<std::string> picked;
            std::set<int> n;
            for (const std::string& t : modset::parts(now)) picked.insert(std::to_string(modset::numberOf(t)));
            if (!modSettingPickMore(*v_, at, label, items, picked) || picked.empty()) return std::nullopt;
            for (const std::string& p : picked) n.insert(modset::numberOf(p));
            return modset::withNumbers(now, n);
        }
        case modset::Kind::States: {
            std::vector<ListPickItem> items;
            std::set<std::string> picked;
            for (const modset::State& s : modset::states()) items.push_back({tr(s.name), L"", s.id});
            for (const std::string& t : modset::parts(now)) {
                picked.insert(t);
                if (t.find('(') != t.npos) items.push_back({widen(t), L"", t});  // (order( ) and animation( ) of the file)
            }
            if (!modSettingPickMore(*v_, at, label, items, picked) || picked.empty()) return std::nullopt;
            std::vector<std::string> out;
            for (const std::string& t : modset::parts(now))
                if (picked.erase(t)) out.push_back(t);
            out.insert(out.end(), picked.begin(), picked.end());
            return modset::joined(out);
        }
        default: {
            const auto v = askText(at, label, now, [&](const std::string& t) { return mp::lineProblemOf(section, key, t); }, kind == modset::Kind::Long, insertsOf(section, key));
            return v && !v->empty() ? v : std::nullopt;
        }
        }
    }
    int addSetting(int x0, int y, const mp::SettingSection& s, const std::wstring& title) {
        std::vector<ListPickItem> items;
        std::set<std::string> have;
        for (const auto& l : s.lines) have.insert(l.key);
        for (const modset::Key& k : modset::keysOf(s.name)) {
            const std::string key = k.key;
            if (have.count(key) || (key == "weapons" && (have.count("units") || !s.name.starts_with("status_screen.weapon"))) || (key == "units" && have.count("weapons"))) continue;
            items.push_back({tr(k.name), L"", key});
        }
        if (items.empty()) return y;
        Flow f{x0, x0, x0 + scale(200), y};
        add(f, tr(L"Add setting"), [this, items, s, title](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::string key;
            if (!modSettingPick(*v_, at, tr(L"Setting"), items, "", key)) return;
            const modset::Key* k = modset::keyOf(s.name, key);
            if (const auto v = k ? askKind(at, k->kind, tr(k->name), "", s.name, key) : std::nullopt) apply(was, title, mp::withNewLine(was, s, key, *v));
        });
        return y + scale(34);
    }
};
