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

enum class Kind { Units, Weapons, Unit, Image, Players, Radius, States, Color, Flag, Long, Expression };
struct Key {
    const char* key;
    const wchar_t* name;
    Kind kind = Kind::Expression;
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
    static const std::vector<Key> upgrade = with({{"units", L"Units", Kind::Units}, {"condition", L"Condition"}, {"state", L"Unit state", Kind::States}},
                                                 {{"player_color", L"Player color", Kind::Color}, {"player_color_palette", L"Player color palette"}});
    static const std::vector<Key> aura = with({{"source_unit", L"From units", Kind::Units}, {"source_condition", L"From units, condition"}, {"radius", L"Radius", Kind::Radius}, {"affected_players", L"Players", Kind::Players},
                                               {"target_condition", L"Condition"}, {"overlay", L"Image above unit", Kind::Image}, {"underlay", L"Image below unit", Kind::Image}}, {});
    static const std::vector<Key> tooltip = {{"units", L"Units", Kind::Units}, {"weapons", L"Weapons", Kind::Weapons}, {"condition", L"Condition"}, {"text", L"Text", Kind::Long}};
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

class ModSettingsPart {
public:
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        std::wstring tip;
    };
    // Starts a paint: what is painted from now on is on `v`, with the mouse at `mouse`; the click areas go into `hits`.
    void begin(draw::View& v, draw::Canvas& c, draw::Point mouse, std::vector<Hit>& hits) { v_ = &v, c_ = &c, mouse_ = mouse, hits_ = &hits; }
    static int controlLeft(int x0) { return x0 + scale(230); }
    void forget() { open_.clear(), page_ = 0; }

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
        } else {
            std::wstring beside;
            if (const int n = now && s.type == mp::SettingType::Number ? modset::numberOf(*now) : -1; n >= 0) beside = aside(s.section, key, n);
            chip(f, now ? widen(*now) : tr(L"Default"), [this, &s, set, label](draw::Rect at) {
                const std::string was = gModPage.ini;
                const auto old = mp::value(was, s.section, s.key);
                if (const auto v = ask(at, label, old.value_or(""), s.section, s.key)) set(was, v->empty() ? std::nullopt : v);
            }, tip, !now, bad);
            word(f, beside);
        }
        const int bottom = f.y + scale(32);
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
                    chip(f, entryText("sprites", modset::numberOf(p[1])), pick(1, "sprites"), tr(L"Sprite of the attack"));
                    chip(f, widen(p[2]), [this, l, p, put, label](draw::Rect at) {
                        const std::string was = gModPage.ini;
                        const auto v = askText(at, label, p[2], [&](const std::string& t) { return mp::lineProblemOf("orders", "bunker_unit", p[0] + "," + p[1] + "," + t); });
                        if (v && !v->empty()) put(was, 2, *v);
                    }, tr(L"Number of directions of the sprite"));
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
            y = head(x0, y, w, key, title, modSettingPicture("upgrades", id), "units", units, {});
            if (!open_.count(key)) continue;
            for (const auto* s : of[id]) {
                int level = 0, i = 0;
                upgradeOf(s->name, i, level);
                const draw::Rect r{x0 + scale(26), y, x0 + w, y + scale(32)};
                Flow f{r.left, r.left, r.right, y};
                chip(f, tr(L"Level ") + std::to_wstring(level), [this, s = *s, id, level, title](draw::Rect at) {
                    const std::string was = gModPage.ini;
                    const auto nameOf = [id](const std::string& t) { return "upgrade." + std::to_string(id) + ".level." + t; };
                    const auto v = askText(at, tr(L"Level"), std::to_string(level), [&](const std::string& t) { return std::string(modset::numberOf(t) < 0 || modset::numberOf(t) > 255 ? "A number from 0 to 255 is needed" : ""); });
                    if (v && !v->empty()) apply(was, title, mp::withSectionName(was, s, nameOf(*v)));
                }, L"");
                sectionButtons(r, *s, title);
                y = body(x0 + scale(26), r.bottom, w - scale(26), *s, title) + scale(6);
            }
            Flow f{x0 + scale(26), x0 + scale(26), x0 + w, y};
            y = addButton(f.left, y, tr(L"Add level"), [this, id, title, last = *of[id].back()] {
                int i = 0, level = 0;
                upgradeOf(last.name, i, level);
                std::string units = "0";
                for (const auto& l : last.lines)
                    if (l.key == "units") units = l.value;
                apply(gModPage.ini, title, mp::withNewSection(gModPage.ini, "upgrade." + std::to_string(id) + ".level." + std::to_string(std::min(level + 1, 255)), {{"units", units}}, last.line));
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
            y = head(x0, y, w, key, title, units.empty() ? draw::Image{} : modSettingPicture("units", units[0]), "", {}, what);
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
                else if (l.key == "text") text = widen(l.value);
                if (l.key != "units" && l.key != "weapons") continue;
                dat = l.key == "weapons" ? "weapons" : "units";
                for (const std::string& t : modset::parts(l.value))
                    if (const int u = modset::numberOf(t); u >= 0) ids.push_back(u);
            }
            y = head(x0, y, w, key, nameOf(s.name), {}, dat, ids, text);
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
            const auto text = askText(at, tr(L"Text"), "", [&](const std::string& t) { return mp::lineProblemOf(kind, "text", t); });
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
        else modPageEdit(step, now);
        v_->invalidate();
    }
    // A text in a box under `at`; nothing: canceled, or `problem` says what is wrong with it.
    std::optional<std::string> askText(draw::Rect at, const std::wstring& title, const std::string& now, const std::function<std::string(const std::string&)>& problem, bool lines = false) {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = title, spec.initial = now;
        lines = lines && now.find("\\\\") == std::string::npos;  // (a \n of the file is a line in the box)
        if (lines) {
            spec.code = true, spec.rows = 4;
            for (size_t k = 0; (k = spec.initial.find("\\n", k)) != std::string::npos; ++k) spec.initial.replace(k, 2, "\n");
        }
        std::string v;
        if (!shellEditValue(*v_, at, spec, v)) return std::nullopt;
        std::erase(v, '\r');
        while (!lines && !v.empty() && v.back() == '\n') v.pop_back();
        std::string out;
        for (const char ch : v) out += ch == '\n' ? lines ? "\\n" : " " : std::string(1, ch);
        out = modset::trimmed(out);
        if (const std::string bad = out.empty() ? "" : problem(out); !bad.empty()) return setMessage(widen(bad)), std::nullopt;
        return out;
    }
    std::optional<std::string> ask(draw::Rect at, const std::wstring& title, const std::string& now, const std::string& section, const std::string& key, bool lines = false) {
        return askText(at, title, now, [&](const std::string& t) { return mp::lineProblemOf(section, key, t); }, lines);
    }
    static std::wstring aside(const std::string& section, const std::string& key, int n) {
        if (section == "supplies") return std::wstring(tr(L"Supply ")) + std::to_wstring(n / 2) + (n % 2 ? L".5" : L"");
        if (section == "timers" || key == "cycle") return tintNumber(float(stardraft::secondsOfFrames(n)), 1) + std::wstring(tr(L" s"));
        return {};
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
    void word(Flow& f, const std::wstring& text) {
        if (text.empty()) return;
        const draw::Rect r = place(f, c_->measure(text) + scale(2));
        c_->text(r, text, kDim, draw::kLeft | draw::kMiddle);
    }
    void textChip(Flow& f, const mp::SettingLine& l, const std::string& section, const std::wstring& title, bool lines = false) {
        chip(f, widen(l.value), [this, l, section, title, lines](draw::Rect at) {
            const std::string was = gModPage.ini;
            if (const auto v = ask(at, title, l.value, section, l.key, lines); v && v->empty() && needed(section, l.key)) setMessage(tr(L"A value is needed"));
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
        if (hot && remove) {
            const draw::Rect x{r.right - scale(14), r.top, r.right, r.top + scale(14)};
            c_->fill(x, kCtl);
            kitpaint::drawGlyph(*c_, x, UiIcon::Close, over(x) ? kTrigRed : kText, 10);
            hit(x, std::move(remove), tr(L"Remove ") + text);
        }
        hit(r, [click = std::move(click), r] { click(r); }, text);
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
                    const std::wstring text = widen(two[1]);
                    if (f.x > f.left && f.x + scale(48) + c_->measure(text) + scale(70) > f.right) f.x = f.left, f.y += scale(32);  // (a pair stays together)
                    tile(f, "units", modset::numberOf(two[0]), [this, two, put, title](draw::Rect at) {
                        const std::string was = gModPage.ini;
                        std::string u;
                        if (modSettingPick(*v_, at, title, ::entryItems("units"), std::to_string(modset::numberOf(two[0])), u)) put(was, u + ": " + two[1]);
                    }, [put] { put(gModPage.ini, ""); });
                    chip(f, text, [this, two, put, title, &s](draw::Rect at) {
                        const std::string was = gModPage.ini;
                        const auto v = askText(at, title, two[1], [&](const std::string& t) { return mp::valueProblem(s, two[0] + ":" + t); });
                        if (v && !v->empty()) put(was, two[0] + ": " + *v);
                    }, tr(L"Time in frames"));
                    word(f, aside("timers", "", n));
                    f.x += scale(10);
                }
            }
        add(f, tr(L"Add unit"), [this, title, &s](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::string u;
            if (!modSettingPick(*v_, at, title, ::entryItems("units"), "", u)) return;
            const auto v = askText(at, title, "", [&](const std::string& t) { return mp::valueProblem(s, u + ":" + t); });
            if (!v || v->empty()) return;
            const auto old = mp::value(was, s.section, s.key);
            apply(was, title, mp::withValue(was, s.section, s.key, (old && !old->empty() ? *old + ", " : "") + u + ": " + *v));
        });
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
            chip(f, at[k] == "rclick" ? tr(L"Right click") : n >= 0 ? entryText("orders", n) : tr(L"Default"), [this, k, at0 = at[0], at1 = at[1], title, set](draw::Rect r) {
                const std::string was = gModPage.ini;
                std::string now[2] = {at0, at1}, v;
                std::vector<ListPickItem> items = ::entryItems("orders");
                if (k) items.insert(items.begin(), {tr(L"Right click"), L"", "rclick"});
                if (!modSettingPick(*v_, r, title, items, now[k] == "rclick" ? now[k] : std::to_string(modset::numberOf(now[k])), v)) return;
                now[k] = v;
                if (now[1 - k].empty()) now[1 - k] = k ? "6" : "rclick";  // (the form has both; 6: Move)
                set(was, "ground: " + now[0] + ", unit: " + now[1]);
            }, names[k], n < 0 && at[k] != "rclick");
        }
    }

    // --- The sections that repeat ---
    // The row of a list's item: a click opens or closes it.
    int head(int x0, int y, int w, const std::string& key, const std::wstring& title, draw::Image img, const std::string& dat, const std::vector<int>& ids, const std::wstring& text) {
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
        return r.bottom;
    }
    void sectionButtons(draw::Rect r, const mp::SettingSection& s, const std::wstring& title) {
        const draw::Rect del{r.right - scale(28), r.top + scale(3), r.right - scale(2), r.top + scale(29)};
        kitpaint::drawIconFace(*c_, del, UiIcon::Delete, kitpaint::Tone::Danger, false, over(del));
        hit(del, [this, s, title] {
            std::erase_if(open_, [](const std::string& k) { return k[0] != 'u'; });  // (the numbers of the ones after it change)
            apply(gModPage.ini, title, mp::withoutSection(gModPage.ini, s));
        }, tr(L"Delete"));
    }
    // Every line of a section with its control, then the button that adds a setting.
    int body(int x0, int y, int w, const mp::SettingSection& s, const std::wstring& title) {
        for (const mp::SettingLine& l : s.lines) {
            const modset::Key* k = modset::keyOf(s.name, l.key);
            const bool bad = !mp::lineProblemOf(s.name, l.key, l.value).empty();
            const std::wstring label = k ? tr(k->name) : widen(l.key);
            Flow f = flow(x0, y, w);
            const bool beside = &l == &s.lines.front() && !s.name.starts_with("upgrade");  // (the section's Delete is in this row)
            if (beside) f.right -= scale(30);
            const int top = y;
            const auto set = [this, l, label](const std::string& was, const std::string& v) { apply(was, label, mp::withLineValue(was, l.line, v)); };
            const modset::Kind kind = !k || bad ? modset::Kind::Expression : k->kind;
            switch (kind) {
            case modset::Kind::Units: numbers(f, "units", l.value, label, 1, set); break;
            case modset::Kind::Weapons: numbers(f, "weapons", l.value, label, 1, set); break;
            case modset::Kind::Unit:
                if (const int u = modset::numberOf(l.value); u >= 0) {
                    tile(f, "units", u, [this, u, set, label](draw::Rect at) {
                        const std::string was = gModPage.ini;
                        std::string v;
                        if (modSettingPick(*v_, at, label, ::entryItems("units"), std::to_string(u), v)) set(was, v);
                    }, nullptr);
                    word(f, entryText("units", u));
                } else {
                    textChip(f, l, s.name, label);
                }
                break;
            case modset::Kind::Image: image(f, l, label, set); break;
            case modset::Kind::Radius: {
                const bool circle = l.value.starts_with("bw_circle"), square = l.value.starts_with("square");
                const std::string n = modset::trimmed(l.value.substr(circle ? 9 : square ? 6 : 0));
                chip(f, widen(n), [this, l, n, set, label, circle, square](draw::Rect at) {
                    const std::string was = gModPage.ini;
                    const std::string form = circle ? "bw_circle " : square ? "square " : "";
                    if (const auto v = askText(at, label, n, [&](const std::string& t) { return mp::lineProblemOf("aura", "radius", form + t); }); v && !v->empty()) set(was, form + *v);
                }, tr(L"Radius in pixels"));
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
                textChip(f, l, s.name, label);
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
            case modset::Kind::Long:
            case modset::Kind::Expression: 
                textChip(f, l, s.name, label, kind == modset::Kind::Long);
                if (const int t = kind == modset::Kind::Long ? modset::textOf(l.value) : 0) {  // (the game text: a click opens it)
                    f.x = f.left, f.y += scale(32);
                    chip(f, statString(t), [t](draw::Rect) { dataGoTo("strings", t); }, tr(L"Open in Strings"));
                }
                break;
            }
            y = f.y + scale(32);
            const draw::Rect row{x0, top, x0 + w, y};
            c_->text({x0, top, controlLeft(x0) - scale(8), top + scale(32)}, label, kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            if (!needed(s.name, l.key)) removeIn(row, l, label, beside);
        }
        return addSetting(x0, y, s, title);
    }
    // The row's button; `beside`: the section's own button is at the right end of this row.
    void removeIn(draw::Rect row, const mp::SettingLine& l, const std::wstring& label, bool beside) {
        if (beside) row.right -= scale(28);
        removeButton(row, [this, l, label] { apply(gModPage.ini, label, mp::withoutLine(gModPage.ini, l.line)); });
    }
    void image(Flow& f, const mp::SettingLine& l, const std::wstring& label, std::function<void(const std::string&, const std::string&)> set) {
        const std::string sized = l.value.starts_with("with_dat_size") ? "with_dat_size " : "";
        const int id = modset::numberOf(modset::trimmed(l.value.substr(sized.empty() ? 0 : sized.size() - 1)));
        const auto pick = [this, sized, id, label, set](draw::Rect at) {
            const std::string was = gModPage.ini;
            std::string v;
            if (modSettingPick(*v_, at, label, ::entryItems("images"), std::to_string(id), v)) set(was, sized + v);
        };
        const draw::Rect r = place(f, scale(34));
        kitpaint::drawChipFace(*c_, r, over(r));
        if (id >= 0 && id < datEntries("images")) {
            c_->pushClip({r.left + 1, r.top + 1, r.right - 1, r.bottom - 1});
            modSettingDrawImage(*c_, id, r);
            c_->popClip();
        }
        hit(r, [pick, r] { pick(r); }, entryText("images", id));
        chip(f, entryText("images", id), pick, widen(l.key));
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
            const auto v = ask(at, label, now, section, key, kind == modset::Kind::Long);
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
