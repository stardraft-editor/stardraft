// The unit effects and the auras of the plugin mtl as sentences (included in ModSettingsPart, views_mod_settings.inc): a card with the
// look of a block (views_block_rows.inc), "Marine regenerate 2.25 life per second while Hit points % below 50". One effect with a value for
// each level of an upgrade is one card with a table (stardraft::mod_plugins::effectCards), and stays as many sections in the file.
private:
    using Sec = mp::SettingSection;
    using Line = mp::SettingLine;
    // A value's words in a sentence: "attack every [0.5] s". `raw`: the ones after a formula, which is in the file's units. `more`: an
    // aura's, whose value is added ("get [-0.2] s attack cooldown"). `what`: after `raw` in an aura, when `raw` does not name the value.
    struct Say {
        const char* key;
        const wchar_t *before, *after, *raw, *more;
        const wchar_t* what = nullptr;
    };
    static const Say* sayOf(const std::string& key) {
        static const std::vector<Say> all = {
            {"hp_regen", L"regenerate", L"life per second", L"/ 256 life per frame", nullptr},
            {"shield_regen", L"regenerate", L"shields per second", L"/ 256 shields per frame", nullptr},
            {"energy_regen", L"regenerate", L"energy per second", L"/ 256 energy per frame", nullptr},
            {"resource_regen", L"regenerate", L"resources per second", L"/ 256 resources per frame", nullptr},
            {"cooldown", L"attack every", L"s", L"frames", L"s attack cooldown", L"attack cooldown"},
            {"ground_cooldown", L"attack ground every", L"s", L"frames", L"s ground attack cooldown", L"ground attack cooldown"},
            {"air_cooldown", L"attack air every", L"s", L"frames", L"s air attack cooldown", L"air attack cooldown"},
            {"unload_cooldown", L"unload a unit every", L"s", L"frames", L"s unload cooldown", L"unload cooldown"},
            {"larva_timer", L"make a Larva every", L"s", L"x 9 frames", L"s Larva timer", L"Larva timer"},
            {"creep_spread_timer", L"spread creep every", L"s", L"x 9 frames", L"s creep timer", L"creep timer"},
            {"mineral_harvest_time", L"harvest minerals in", L"s", L"frames", L"s mineral harvest time", L"mineral harvest time"},
            {"gas_harvest_time", L"harvest gas in", L"s", L"frames", L"s gas harvest time", L"gas harvest time"},
            {"mineral_harvest_carry", L"carry", L"minerals", L"minerals", L"minerals carried"},
            {"mineral_harvest_reduce", L"take", L"minerals from the field", L"minerals from the field", L"minerals taken from the field"},
            {"gas_harvest_carry", L"carry", L"gas", L"gas", L"gas carried"},
            {"gas_harvest_reduce", L"take", L"gas from the geyser", L"gas from the geyser", L"gas taken from the geyser"},
            {"gas_harvest_carry_depleted", L"carry", L"gas from a depleted geyser", L"gas from a depleted geyser", L"gas carried from a depleted geyser"},
        };
        for (const Say& s : all)
            if (key == s.key) return &s;
        return nullptr;
    }
    // One effect of the page: its sections from the lowest level, with the upgrade that turns it on.
    struct Effect {
        std::vector<Sec> s;
        int upgrade = 0;
        std::vector<mp::EffectLevels> levels;
        bool aura = false, from = false, over = false;  // (from: the mod's, on a mission's page; over: in place of the mod's)
        bool table() const { return s.size() > 1; }
    };
    using EffectPtr = std::shared_ptr<const Effect>;

    static const Line* lineIn(const Sec& s, const std::string& key) {  // (the last one counts)
        const Line* out = nullptr;
        for (const Line& l : s.lines)
            if (l.key == key) out = &l;
        return out;
    }
    static bool shared(const std::string& key) { return key == "units" || key == "condition" || key == "state"; }
    // What an effect changes, in the order of its lines.
    static std::vector<std::string> valueKeys(const Effect& e) {
        std::vector<std::string> out;
        for (const Sec& s : e.s)
            for (const Line& l : s.lines)
                if (!shared(l.key) && std::find(out.begin(), out.end(), l.key) == out.end()) out.push_back(l.key);
        return out;
    }
    // The sections from the end of the text: the lines before a change stay where they are.
    static std::vector<const Sec*> fromEnd(const Effect& e) {
        std::vector<const Sec*> out;
        for (const Sec& s : e.s) out.push_back(&s);
        std::sort(out.begin(), out.end(), [](const Sec* a, const Sec* b) { return a->line > b->line; });
        return out;
    }
    // A key in each section of the effect: a value (one line of it), or none.
    static std::string withAll(std::string text, const Effect& e, const std::string& key, const std::function<std::optional<std::string>(const Sec&)>& value) {
        for (const Sec* s : fromEnd(e)) {
            const std::optional<std::string> v = value(*s);
            bool done = false;
            for (size_t k = s->lines.size(); k-- > 0;) {
                const Line& l = s->lines[k];
                if (l.key != key) continue;
                if (!v || done) text = mp::withoutLine(text, l.line);
                else if (done = true; *v != l.value) text = mp::withLineValue(text, l.line, *v);
            }
            if (v && !done) text = mp::withNewLine(text, *s, key, *v);
        }
        return text;
    }
    static std::string withAll(const std::string& text, const Effect& e, const std::string& key, const std::optional<std::string>& v) {
        return withAll(text, e, key, [&](const Sec&) { return v; });
    }
    static std::string withoutEffect(std::string text, const Effect& e) {
        for (const Sec* s : fromEnd(e)) text = mp::withoutSection(text, *s);
        return text;
    }
    // The effect's sections with another upgrade or level (`level` of its first section; the others keep their distance).
    std::string withSwitch(const std::string& was, const Effect& e, int upgrade, int level) {
        const auto nameOfSec = [&](const Sec& s) {
            int u = 0, l = 0;
            upgradeOf(s.name, u, l);
            int u0 = 0, first = 0;
            upgradeOf(e.s.front().name, u0, first);
            return upgradeName(upgrade, std::min(255, level + l - first));
        };
        const bool theirs = upgrade != e.upgrade && d_.below() && inMod(upgrade) && std::all_of(sections().begin(), sections().end(), [&](const Sec& s) { int u = 0, l = 0; return !upgradeOf(s.name, u, l) || u != upgrade || inherited(s.line); });
        std::string now = was;
        if (!theirs) {
            for (const Sec* s : fromEnd(e)) now = mp::withSectionName(now, *s, nameOfSec(*s));
            return upgrade == e.upgrade || e.from ? now : withoutCopy(now, e.upgrade);
        }
        now = mp::withUpgradeOf(*d_.below(), withoutEffect(now, e), upgrade);  // (beside the mod's levels of it, which the mission gets with this change)
        for (size_t k = e.s.size(); k-- > 0;) now = withSectionOf(now, upgrade, nameOfSec(e.s[k]), valuesIn(e.s[k]));
        return e.from ? now : withoutCopy(now, e.upgrade);
    }
    // A mission's text after an effect left the upgrade: when only the mod's own levels of it are left, they are not the mission's.
    std::string withoutCopy(const std::string& text, int upgrade) const {
        if (!inMod(upgrade)) return text;
        const auto of = [upgrade](std::vector<Sec> all) {
            std::erase_if(all, [&](const Sec& s) { int u = 0, l = 0; return !upgradeOf(s.name, u, l) || u != upgrade; });
            return all;
        };
        const std::vector<Sec> left = of(mp::sections(text)), mod = of(mods_);
        if (!std::equal(left.begin(), left.end(), mod.begin(), mod.end(), [](const Sec& a, const Sec& b) { return same(a, b); })) return text;
        std::string now = text;
        for (size_t k = left.size(); k-- > 0;) now = mp::withoutSection(now, left[k]);
        return now;
    }
    static std::vector<std::pair<std::string, std::string>> valuesIn(const Sec& s) {
        std::vector<std::pair<std::string, std::string>> out;
        for (const Line& l : s.lines) out.push_back({l.key, l.value});
        return out;
    }
    // A new section after the last one of its upgrade: a mission takes all levels of an upgrade or none.
    static std::string withSectionOf(const std::string& text, int upgrade, const std::string& name, const std::vector<std::pair<std::string, std::string>>& values) {
        int after = -1;
        for (const Sec& s : mp::sections(text))
            if (int u = 0, l = 0; upgradeOf(s.name, u, l) && u == upgrade) after = s.line;
        return mp::withNewSection(text, name, values, after);
    }
    bool inMod(int upgrade) const {
        return d_.below() && std::any_of(mods_.begin(), mods_.end(), [&](const Sec& s) { int u = 0, l = 0; return upgradeOf(s.name, u, l) && u == upgrade; });
    }

    // --- The upgrades that can turn an effect on ---
    // The upgrades that the data, the buttons, the requirements or these settings use.
    std::set<int> usedUpgrades() {
        std::set<int> out;
        for (const auto& sc : DatSchema::all()) {
            const DatTable* t = datTable(datTabOf(sc.name));
            if (!t) continue;
            for (const auto& f : t->schema().fields)
                if (f.ref == "upgrades")
                    for (int i = 0; i < t->schema().entries; ++i)
                        if (f.covers(i)) out.insert(int(t->value(f, i)));
        }
        for (int k = 0; k < stardraft::Requirements::kKinds; ++k)
            for (int i = 0; i < dataExtras().reqs.entries(k); ++i)
                for (const auto& r : dataExtras().reqs.list(k, i).ops)
                    if (const char* kind = requirementOpArgKind(r); kind && std::string_view(kind) == "upgrades") out.insert(requirementOpValue(r));
        for (int b = 0; b < dataExtras().buttons.count(); ++b)
            for (const auto& btn : dataExtras().buttons.set(b)) {
                const auto *c = stardraft::ButtonSets::condition(btn.condition), *a = stardraft::ButtonSets::action(btn.action);
                if (c && c->arg && std::string_view(c->arg) == "upgrades") out.insert(btn.conditionArg);
                if (a && a->arg && std::string_view(a->arg) == "upgrades") out.insert(btn.actionArg);
            }
        for (const std::vector<Sec>* all : std::initializer_list<const std::vector<Sec>*>{&sections(), &mods_}) {
            for (const Sec& s : *all)
                if (int u = 0, l = 0; upgradeOf(s.name, u, l)) out.insert(u);
            out.merge(mp::upgradesIn(*all));
        }
        return out;
    }
    std::vector<int> freeUpgrades() {
        const std::set<int> used = usedUpgrades();
        std::vector<int> out;
        for (int k = 0; k < std::min(256, datEntries("upgrades")); ++k)
            if (!used.count(k) && !datReserved("upgrades", k)) out.push_back(k);
        return out;
    }
    std::vector<ListPickItem> upgradeItems() {
        std::vector<ListPickItem> all = ::entryItems("upgrades"), out;
        const std::vector<int> open = freeUpgrades();
        for (const bool used : {false, true})
            for (ListPickItem& i : all) {
                const int id = modset::numberOf(i.value);
                if (id < 0 || id > 255 || (std::find(open.begin(), open.end(), id) == open.end()) != used) continue;
                i.section = tr(used ? L"Used in the mod" : L"Not used");
                out.push_back(i);
            }
        return out;
    }
    // The upgrade of an effect that always counts: its level 0. One that has no other level, so that nothing ends the effect.
    int alwaysUpgrade(int now) {
        std::map<int, int> most;  // (the highest level of each)
        for (const Sec& s : sections())
            if (int u = 0, l = 0; upgradeOf(s.name, u, l)) most[u] = std::max(most[u], l + (inherited(s.line) ? 256 : 0));
        if (now >= 0 && most.count(now) && !most[now]) return now;
        for (const auto& [u, l] : most)
            if (!l && !inMod(u)) return u;
        const std::vector<int> open = freeUpgrades();
        return open.empty() ? 60 : open.back();
    }

    // --- The words and chips of a sentence ---
    void say(Flow& f, const std::wstring& text) {  // (each word goes to the next line on its own)
        for (size_t from = 0; from < text.size();) {
            const size_t to = std::min(text.find(L' ', from), text.size());
            const std::wstring one = text.substr(from, to - from);
            const bool close = one == L"," || one == L")";
            if (close && f.x > f.left) f.x -= gapW();
            const draw::Rect r = place(f, c_->measure(one) + 1);
            c_->text(r, one, inherit_ ? kDim : kText, draw::kLeft | draw::kMiddle);
            from = to + 1;
        }
    }
    void pick(Flow& f, const std::wstring& text, std::function<void(draw::Rect)> click, const std::wstring& tip, std::function<void()> remove = nullptr, Menu menu = nullptr) {
        const draw::Rect r = place(f, chipW(c_->measure(text), false));
        kitpaint::drawChipFace(*c_, r, over(r));
        c_->text(r, text, inherit_ ? kDim : kTrigBlue, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        if (remove) closeButton(r, std::move(remove), tr(L"Remove"));
        hit(r, [click = std::move(click), r] { click(r); }, tip);
        hits_->back().menu = std::move(menu);
    }
    // The units of a list. mtl takes Any unit for an effect (it skips the other groups, except to change a unit), and no group for an aura's
    // source: such a group is in the list only when the file has it.
    static std::vector<ListPickItem> unitItems(bool aura, const std::set<int>& now = {}) {
        std::vector<ListPickItem> out = ::entryItems("units");
        const auto groups = unitGroups();
        size_t at = 0;
        for (size_t k = 0; k < groups.size(); ++k) {
            const int id = int(229 + k);
            std::erase_if(out, [&](const ListPickItem& i) { return i.value == std::to_string(id); });
            if ((!k && !aura) || now.count(id)) out.insert(out.begin() + std::ptrdiff_t(at++), {tr(groups[k]), L"", std::to_string(id)});
        }
        return out;
    }
    static std::vector<const wchar_t*> unitGroups() { return {L"Any unit", L"Men", L"Buildings", L"Factories"}; }  // (229 to 232)

public:
    static std::wstring unitText(int id) { return id >= 229 && id <= 232 ? std::wstring(tr(unitGroups()[size_t(id - 229)])) : entryText("units", id); }

private:
    // The units of an effect: by name, or many as pictures. A click opens the list with checks.
    void units(Flow& f, const EffectPtr& e, const std::string& key, const std::wstring& title) {
        const Line* l = lineIn(e->s.front(), key);
        const std::vector<std::string> all = modset::parts(l ? l->value : "");
        const auto set = [this, e, key, title](const std::string& was, const std::set<int>& n) {
            apply(was, title, withAll(was, *e, key, [&](const Sec& s) { const Line* o = lineIn(s, key); return std::optional(modset::withNumbers(o ? o->value : "", n)); }));
        };
        std::set<int> now;
        for (const std::string& t : all) now.insert(modset::numberOf(t));
        const auto edit = [this, title, now, set, aura = e->aura](draw::Rect at) {
            const std::string was = ini();
            std::set<std::string> checked;
            for (const int n : now) checked.insert(std::to_string(n));
            if (!modSettingPickMore(*v_, at, title, unitItems(aura, now), checked) || checked.empty()) return;
            std::set<int> n;
            for (const std::string& p : checked) n.insert(modset::numberOf(p));
            if (n != now) set(was, n);
        };
        if (all.empty()) return pick(f, tr(L"Select units"), edit, title);
        for (const std::string& t : all) {
            const int id = modset::numberOf(t);
            std::function<void()> remove;
            if (now.size() > 1) remove = [this, now, id, set] { auto n = now; n.erase(id), set(ini(), n); };
            const std::wstring name = unitText(id);
            const draw::Image img = modSettingPicture("units", id);
            const bool named = all.size() <= 4 || !img;
            const draw::Rect r = place(f, named ? chipW(c_->measure(name), bool(img)) : scale(24));
            kitpaint::drawChipFace(*c_, r, over(r));
            if (img) c_->fitted(img, {r.left + scale(3), r.top + 1, r.left + scale(21), r.bottom - 1});
            if (named) c_->text({r.left + blockrows::chipPad() + (img ? blockrows::chipIconW() : 0), r.top, r.right - blockrows::chipPad(), r.bottom}, name, inherit_ ? kDim : kTrigBlue, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            if (remove) closeButton(r, remove, tr(L"Remove ") + name);
            hit(r, [edit, r] { edit(r); }, name);
            hits_->back().menu = entryMenu("units", id, std::move(remove));
        }
    }
    Menu lineMenu(const Sec& s, const Line& l, const std::wstring& label, const Set& set, std::function<void()> remove) {
        return [this, section = s.name, l, label, set, remove](draw::Point p) {
            auto items = textItems({p.x, p.y, p.x, p.y}, section, l.key, l.value, label, set);
            items.push_back(menuLine()), items.push_back(menuItem(tr(L"Delete"), UiIcon::Delete, remove, remove != nullptr));
            showMenu(p, std::move(items), label);
        };
    }
    // A value: its chips. `before`: the words that the last one started with (the same ones show once). `cell`: in a table, with no words.
    void value(Flow& f, const Sec& s, const Line& l, std::wstring* before, bool cell) {
        const modset::Key* k = modset::keyOf(s.name, l.key);
        const std::wstring label = k ? tr(k->name) : widen(l.key), tip = widen(l.key + " = " + l.value);
        const Set set = checkedSet(s.name, l.key, [this, l, label](const std::string& was, const std::string& v) { apply(was, label, mp::withLineValue(was, l.line, v)); });
        const std::function<void()> remove = [this, l, label] { apply(ini(), label, mp::withoutLine(ini(), l.line)); };
        const Menu menu = lineMenu(s, l, label, set, remove);
        const auto start = [&](const wchar_t* words) {
            if (cell) return;
            const std::wstring t = tr(words);
            if (before && *before != t) say(f, t);
            if (before) *before = t;
        };
        const auto formula = [&](const std::string& text, const Set& put) {
            pick(f, widen(text), [this, text, put, label, section = s.name, key = l.key](draw::Rect at) {
                const std::string was = ini();
                const auto v = askText(at, label, text, [&](const std::string& t) { return mp::lineProblemOf(section, key.starts_with("player_color") ? "hp_regen" : key, t); }, false, modset::formulaItems(false));
                if (v && !v->empty() && *v != text) put(was, *v);
            }, tip, cell || key(l, "player_color") ? nullptr : remove, menu);
        };
        if (!k || !mp::lineProblemOf(s.name, l.key, l.value).empty()) return badLine(f, s, l, label, menu);
        const Say* words = sayOf(l.key);
        switch (k->kind) {
        case modset::Kind::Unit: {
            start(L"change into");
            const int u = modset::numberOf(l.value);
            if (u < 0) return formula(l.value, set);
            const std::wstring wrong = s.name == "aura" ? std::wstring() : changeProblem(s);
            const auto items = [s] { return s.name == "aura" ? ::entryItems("units") : changeItems(unitsOf(s)); };
            bad_ = !wrong.empty();
            choice(f, entryText("units", u), {label, items, std::to_string(u), set}, bad_ ? wrong : tip, "units", u, cell ? nullptr : remove, menu);
            bad_ = false;
            return;
        }
        case modset::Kind::Flag: {
            const bool energy = l.key == "show_energy";
            const int n = modset::numberOf(l.value);
            if (before) before->clear();
            if (n < 0) return start(energy ? L"show energy when not 0:" : L"show shields when not 0:"), formula(l.value, set);
            const auto items = [energy] { return std::vector<ListPickItem>{{tr(energy ? L"show energy" : L"show shields"), L"", "1"}, {tr(energy ? L"hide energy" : L"hide shields"), L"", "0"}}; };
            return choice(f, items()[n ? 0 : 1].label, {label, items, n ? "1" : "0", set}, tip, "", -1, cell ? nullptr : remove, menu);
        }
        case modset::Kind::Color:
        case modset::Kind::Palette: {
            const bool palette = k->kind == modset::Kind::Palette;
            const std::vector<std::string> all = modset::parts(l.value.size() > 2 ? l.value.substr(1, l.value.size() - 2) : "");
            start(palette ? L"have the palette" : L"have the color");
            if (palette) {
                const std::string now = "(" + modset::joined(all) + ")";
                std::wstring name = tr(L"Custom");
                for (const ListPickItem& i : paletteItems())
                    if (i.value == now) name = i.label;
                choice(f, name, {label, [] { return paletteItems(); }, now, set}, tip, "", -1, cell ? nullptr : remove, menu);
            } else {
                int v[3] = {-1, -1, -1};
                for (size_t p = 0; p < 3 && p < all.size(); ++p) v[p] = modset::numberOf(all[p]);
                if (v[0] >= 0 && v[1] >= 0 && v[2] >= 0) {
                    const draw::Rect r = place(f, scale(24));
                    const auto b = [&](int p) { return uint8_t(std::clamp(v[p], 0, 255)); };
                    c_->roundBox(r, draw::rgb(b(0), b(1), b(2)), kBorderStrong, float(scale(3)));
                }
            }
            for (size_t p = 0; p < all.size() && !(palette && cell); ++p) {
                const Set put = [set, p, text = l.value](const std::string& was, const std::string& v) { set(was, mp::withTuplePart(text, p, v)); };
                const auto a = mp::numberParts(all[p]);
                if (!a || a->kind != PartKind::Number) {
                    formula(all[p], put);
                    continue;
                }
                Num n;
                n.now = a->number, n.min = std::min(0LL, a->number), n.max = std::max(255LL, a->number), n.shown.by = palette ? 1 : 4;
                numberChip(f, n, label, [put](const std::string& was, std::optional<long long> v) {
                    if (v) put(was, std::to_string(*v));
                }, palette ? tr(L"Palette color") : p == 0 ? tr(L"Red") : p == 1 ? tr(L"Green") : tr(L"Blue"), L"", menu);
            }
            return;
        }
        default: break;
        }
        const bool more = s.name == "aura" && words && words->more;
        const auto a = mp::numberParts(l.value);
        const bool never = !more && a && a->kind == PartKind::Number && a->number < 0 && (l.key == "larva_timer" || l.key == "creep_spread_timer");
        if (words) start(more ? L"get" : !never ? words->before : l.key == "larva_timer" ? L"make a Larva" : L"spread creep");
        if (!a || a->kind != PartKind::Number) {
            formula(l.value, set);
            if (words) say(f, tr(more && !words->what ? words->more : words->raw));
            if (more && words->what) say(f, tr(words->what));
            return;
        }
        Num n = effectNow(s.name, l.key, a->number);
        n.quiet = !cell;
        numberChip(f, n, label, [set](const std::string& was, std::optional<long long> v) {
            if (v) set(was, std::to_string(*v));
        }, tip, L"", menu, cell ? nullptr : remove);
        if (words && !cell && !never) say(f, tr(more ? words->more : words->after));
    }
    static bool key(const Line& l, const char* start) { return l.key.starts_with(start); }
    // A line that mtl does not take, or that a later one replaces: as it is in the file.
    void badLine(Flow& f, const Sec& s, const Line& l, const std::wstring& label, const Menu& menu) {
        const draw::Rect r = place(f, chipW(c_->measure(widen(l.key + " = " + l.value)), false));
        kitpaint::drawChipFace(*c_, r, over(r), false, true);
        c_->text(r, widen(l.key + " = " + l.value), kTrigRed, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        hit(r, [this, section = s.name, l, label, r] {
            const std::string was = ini();
            if (const auto v = askText(r, label, l.value, [&](const std::string& t) { return mp::lineProblemOf(section, l.key, t); }, false, insertsOf(section, l.key)); v && *v != l.value)
                apply(was, label, v->empty() ? mp::withoutLine(was, l.line) : mp::withLineValue(was, l.line, *v));
        }, widen(mp::lineProblemOf(s.name, l.key, l.value)));
        hits_->back().menu = menu;
    }
    // A condition of an effect or an aura (`key`). `alone`: no other term is beside it. False: there is none.
    bool conditionOf(Flow& f, const EffectPtr& e, const std::string& key, const std::wstring& title, bool alone) {
        const Line* l = lineIn(e->s.front(), key);
        if (!l || !mp::lineProblemOf(e->s.front().name, key, l->value).empty()) return false;
        const Set set = [this, e, key, title](const std::string& was, const std::string& v) { apply(was, title, withAll(was, *e, key, v)); };
        const auto clear = [this, e, key, title](const std::string& was) { apply(was, title, withAll(was, *e, key, std::nullopt)); };
        auto root = mp::conditionParts(l->value);
        if (!root) return pick(f, widen(l->value), [this, set, title, key, text = l->value, section = e->s.front().name](draw::Rect at) {
            const std::string was = ini();
            if (const auto v = askText(at, title, text, [&](const std::string& t) { return mp::lineProblemOf(section, key, t); }, false, modset::formulaItems(true)); v && !v->empty() && *v != text) set(was, *v);
        }, tr(L"Formula"), [this, clear] { clear(ini()); }), true;
        auto q = std::make_shared<Condition>();
        q->text = l->value, q->title = title, q->set = set, q->section = e->s.front().name, q->key = key, q->root = std::move(*root), q->clear = clear;
        q->read();
        const Part& r = q->root;
        const bool group = r.kind == PartKind::Group && !r.negated, brackets = group && !alone && r.word == "||";
        if (brackets) say(f, L"(");
        if (group) terms(f, q, r);
        else term(f, q, r, nullptr, 0);
        if (brackets) say(f, L")");
        return true;
    }

    // --- When an effect counts ---
    static std::vector<std::string> statesOf(const Sec& s) {
        std::vector<std::string> out;
        for (const Line& l : s.lines)
            if (l.key == "state")
                for (std::string& t : modset::parts(l.value)) out.push_back(std::move(t));
        return out;
    }
    void setStates(const std::string& was, const EffectPtr& e, const std::vector<std::string>& now) {
        const std::string text = modset::joined(now);
        if (!text.empty() && !mp::lineProblemOf(e->s.front().name, "state", text).empty()) return;
        apply(was, tr(L"Unit state"), withAll(was, *e, "state", text.empty() ? std::nullopt : std::optional(text)));
    }
    static std::vector<ListPickItem> animationItems() {
        std::vector<ListPickItem> out;
        for (const std::string& n : stardraft::iscript::animations()) out.push_back({widen(n), L"", std::to_string(out.size())});
        return out;
    }
    // The orders or animations of a state "order(1, 2)"; empty: canceled, or none.
    std::string askList(draw::Rect at, bool orders, const std::string& now) {
        const std::string inside = now.empty() ? "" : modset::trimmed(now.substr(now.find('(') + 1, now.rfind(')') - now.find('(') - 1));
        std::set<std::string> checked;
        for (const std::string& t : modset::parts(inside)) checked.insert(std::to_string(modset::numberOf(t)));
        auto items = orders ? ::entryItems("orders") : animationItems();
        std::erase_if(items, [](const ListPickItem& i) { return modset::numberOf(i.value) > 255; });
        if (!modSettingPickMore(*v_, at, tr(orders ? L"Order" : L"Animation"), items, checked) || checked.empty()) return "";
        std::set<int> n;
        for (const std::string& t : checked) n.insert(modset::numberOf(t));
        return (orders ? "order(" : "animation(") + modset::withNumbers(inside, n) + ")";
    }
    void state(Flow& f, const EffectPtr& e, const std::vector<std::string>& all, size_t k) {
        const std::string t = all[k];
        const auto remove = [this, e, all, k] { auto v = all; v.erase(v.begin() + std::ptrdiff_t(k)), setStates(ini(), e, v); };
        const auto put = [this, e, all, k](const std::string& was, const std::string& v) {
            if (auto now = all; !v.empty() && v != now[k]) now[k] = v, setStates(was, e, now);
        };
        const Menu menu = [this, remove](draw::Point p) { showMenu(p, {menuItem(tr(L"Delete"), UiIcon::Delete, remove)}, tr(L"Unit state")); };
        const bool orders = t.starts_with("order");
        if (orders || t.starts_with("animation")) {
            std::wstring names;
            for (const std::string& one : modset::parts(t.substr(t.find('(') + 1, t.rfind(')') - t.find('(') - 1))) {
                const int n = modset::numberOf(one);
                const auto& anims = stardraft::iscript::animations();
                names += (names.empty() ? L"" : L" " + std::wstring(tr(L"or")) + L" ") + (orders ? entryText("orders", n) : n >= 0 && size_t(n) < anims.size() ? widen(anims[size_t(n)]) : widen(one));
            }
            say(f, tr(orders ? L"order is" : L"animation is"));
            return pick(f, names, [this, t, orders, put](draw::Rect at) {
                const std::string was = ini();
                put(was, askList(at, orders, t));
            }, widen("state = " + t), remove, menu);
        }
        const auto items = [] {
            std::vector<ListPickItem> out;
            for (const modset::State& s : modset::states()) out.push_back({tr(s.name), L"", s.id});
            return out;
        };
        std::wstring name = widen(t);
        for (const modset::State& s : modset::states())
            if (t == s.id) name = tr(s.name);
        choice(f, name, {tr(L"Unit state"), items, t, put}, widen("state = " + t), "", -1, remove, menu);
    }
    void when(Flow& f, const EffectPtr& e) {
        bool any = false;
        const auto next = [&] { say(f, tr(std::exchange(any, true) ? L"and" : L"while")); };
        const mp::EffectLevels& at = e->levels.front();
        if (!e->table() && !at.always) {
            next();
            upgradeChip(f, e);
            say(f, tr(L"is at level"));
            levelChip(f, e, 0, 0, 255);
            if (at.to < 0) say(f, tr(L"or higher"));
            else if (at.to > at.from) say(f, tr(L"to ") + std::to_wstring(at.to));
        }
        const std::vector<std::string> states = statesOf(e->s.front());
        for (size_t k = 0; k < states.size(); ++k) next(), state(f, e, states, k);
        if (const Line* l = lineIn(e->s.front(), "condition"); l && mp::lineProblemOf(e->s.front().name, "condition", l->value).empty()) {
            const bool alone = !any;
            next();
            conditionOf(f, e, "condition", tr(L"Condition"), alone);
        }
        if (!any && !e->table()) pick(f, tr(L"always"), [this, e](draw::Rect r) { addTo(e, r, false); }, tr(L"Add condition"));
    }
    // On a mission's page: the effect is all that is left of an upgrade of the mod. Without it the mod's effects of the upgrade would count
    // again, so it stays with this upgrade.
    bool fixed(const Effect& e) {
        if (e.aura || !inMod(e.upgrade)) return false;
        size_t all = 0;
        for (const Sec& s : sections())
            if (int u = 0, l = 0; upgradeOf(s.name, u, l) && u == e.upgrade) ++all;
        return all == e.s.size();
    }
    static bool changesUnit(const Effect& e) {  // (mtl does that only when the player gets the level: level 0 has none)
        return std::any_of(e.s.begin(), e.s.end(), [](const Sec& s) { return lineIn(s, "set_unit_id") != nullptr; });
    }
    void upgradeChip(Flow& f, const EffectPtr& e) {
        const bool stays = fixed(*e);
        const auto set = [this, e](const std::string& was, const std::string& v) {
            int u = 0, level = 0;
            upgradeOf(e->s.front().name, u, level);
            apply(was, tr(L"Upgrade"), withSwitch(was, *e, std::stoi(v), level));
        };
        std::function<void()> remove;
        if (!e->table() && !changesUnit(*e)) remove = [this, e, stays] { apply(ini(), tr(L"Upgrade"), withSwitch(ini(), *e, stays ? e->upgrade : alwaysUpgrade(-1), 0)); };
        if (stays) {
            pick(f, entryText("upgrades", e->upgrade), [](draw::Rect) { }, tr(L"Upgrade of the mod"), std::move(remove), entryMenu("upgrades", e->upgrade));
            return;
        }
        choice(f, entryText("upgrades", e->upgrade), {tr(L"Upgrade"), [this] { return upgradeItems(); }, std::to_string(e->upgrade), set}, widen(e->s.front().name), "upgrades", e->upgrade, std::move(remove));
    }
    // --- Change into: mtl stops the game when the two units have another size (unit.rs) ---
    static std::set<int> unitsOf(const Sec& s) {
        std::set<int> out;
        const Line* l = lineIn(s, "units");
        for (const std::string& t : modset::parts(l ? l->value : ""))
            if (const int id = modset::numberOf(t); id >= 0) out.insert(id);
        return out;
    }
    static std::vector<ListPickItem> changeItems(const std::set<int>& units) {
        std::vector<ListPickItem> out = ::entryItems("units");
        std::erase_if(out, [&](const ListPickItem& i) {
            const int into = modset::numberOf(i.value);
            return into < 0 || !std::all_of(units.begin(), units.end(), [&](int u) { return changeFits(u, into); });
        });
        return out;
    }
    // A new value of an effect of these units.
    std::optional<std::string> askValue(draw::Rect at, const modset::Key& k, const std::string& section, const std::set<int>& units) {
        if (std::string_view(k.key) != "set_unit_id") return askKind(at, k.kind, tr(k.name), "", section, k.key);
        const auto items = changeItems(units);
        if (items.empty()) return setMessage(tr(L"These units have different sizes, so they cannot change into the same unit")), std::nullopt;
        std::string one;
        return modSettingPick(*v_, at, tr(k.name), items, "", one) ? std::optional(one) : std::nullopt;
    }

public:
    // `unit`: also a group (229 to 232).
    static bool changeFits(int unit, int into) {
        const DatTable* t = datTable(datTabOf("units"));
        if (!t || into < 0 || into >= t->schema().entries) return true;
        const auto of = [&](const char* name, int id) {
            const DatField* f = t->field(name);
            return f && id >= 0 && id < t->schema().entries && f->covers(id) ? t->value(*f, id) : 0;
        };
        const auto same = [&](int u) {
            for (const char* side : {"Unit Size Left", "Unit Size Up", "Unit Size Right", "Unit Size Down"})
                if (of(side, u) != of(side, into)) return false;
            return true;
        };
        if (unit < 229 || unit > 232) return same(unit);
        const uint32_t flag = unit == 230 ? 8 : unit == 231 ? 16 : unit == 232 ? 32 : 0;
        for (int u = 0; u < 228; ++u)
            if ((of("Staredit Group Flags", u) & flag) == flag && !same(u)) return false;
        return true;
    }
    static std::wstring changeProblem(const Sec& s) {
        const auto wrong = mp::wrongUnitChanges(s, changeFits);
        return wrong.empty() ? std::wstring() : unitText(wrong[0].first) + tr(L" cannot change into ") + unitText(wrong[0].second) + tr(L": they have different sizes, and the game stops");
    }

private:
    void levelChip(Flow& f, const EffectPtr& e, size_t k, int min, int max, std::function<void()> remove = nullptr) {
        Num n;
        n.now = e->levels[k].from, n.min = std::min<long long>(lineIn(e->s[k], "set_unit_id") ? std::max(1, min) : min, n.now), n.max = max;
        numberChip(f, n, tr(L"Level"), [this, e, k](const std::string& was, std::optional<long long> v) {
            if (v) apply(was, tr(L"Level"), mp::withSectionName(was, e->s[k], upgradeName(e->upgrade, int(*v))));
        }, widen(e->s[k].name), L"", nullptr, std::move(remove));
    }

    // --- What an effect can get: a value or a condition ---
    // The conditions that mods use most are first.
    std::vector<ListPickItem> effectItems(const EffectPtr& e, bool values) {
        std::vector<ListPickItem> out;
        const std::vector<std::string> have = valueKeys(*e);
        for (const modset::Key& k : modset::effects())
            if (values && std::find(have.begin(), have.end(), k.key) == have.end()) out.push_back({tr(k.name), tr(L"Effect"), std::string("set:") + k.key});
        for (const char* key : {"player_color", "player_color_palette"})
            if (const modset::Key* k = modset::keyOf(e->s.front().name, key); values && !e->aura && k && std::find(have.begin(), have.end(), key) == have.end()) out.push_back({tr(k->name), tr(L"Effect"), std::string("set:") + key});
        const bool open = !e->table() && e->levels.front().always;
        const std::wstring first = tr(L"Condition");
        if (open) out.push_back({tr(L"Upgrade level"), first, "switch"});
        for (const char* id : {"hitpoints_percent", "deaths", "burrowed"}) out.push_back({tr(modset::wordOf(id)->name), first, id});
        out.push_back({tr(L"Order"), first, "state:order"});
        for (ListPickItem& i : savedItems()) out.push_back(std::move(i));
        const auto states = statesOf(e->s.front());
        for (const modset::State& s : modset::states())
            if (std::string_view(s.id) == "incomplete" || std::string_view(s.id) == "damaged")
                if (std::find(states.begin(), states.end(), s.id) == states.end()) out.push_back({tr(s.name), tr(L"Unit"), std::string("state:") + s.id});
        out.push_back({tr(L"Animation"), tr(L"Unit"), "state:animation"});
        for (ListPickItem& i : modset::conditionItems()) {  // (an effect without the state Not complete never counts for such a unit)
            if (i.value == "hitpoints_percent" || i.value == "deaths" || i.value == "burrowed" || i.value == "order" || i.value == "!completed" || (open && i.value == "upgrade")) continue;
            out.push_back(std::move(i));
        }
        return out;
    }
    std::string askSwitch(draw::Rect at, const Effect& e) {
        std::string id;
        return fixed(e) ? std::to_string(e.upgrade) : modSettingPick(*v_, at, tr(L"Upgrade"), upgradeItems(), "", id) ? id : "";
    }
    void addTo(const EffectPtr& e, draw::Rect at, bool values) {
        const std::string was = ini();
        std::string v;
        if (!modSettingPick(*v_, at, tr(values ? L"Effect" : L"Condition"), effectItems(e, values), "", v)) return;
        const std::string section = e->s.front().name;
        if (v.starts_with("set:")) {
            const std::string key = v.substr(4);
            const modset::Key* k = modset::keyOf(section, key);
            const auto now = k ? askValue(at, *k, section, unitsOf(e->s.front())) : std::nullopt;
            if (!now) return;
            // (mtl changes a unit only when its player gets the level: a table has it from level 1 on, and an effect at level 0 needs a level)
            const bool change = key == "set_unit_id";
            std::string text = withAll(was, *e, key, [&](const Sec& s) { int u = 0, level = 0; return change && e->table() && upgradeOf(s.name, u, level) && !level ? std::optional<std::string>() : now; });
            if (change && !e->table() && !e->levels.front().from) {
                const std::string id = askSwitch(at, *e);
                if (id.empty()) return;
                Effect with = *e;
                for (Sec& s : with.s)
                    for (const Sec& o : mp::sections(text))
                        if (o.line == s.line) s = o;
                text = withSwitch(text, with, std::stoi(id), 1);
            }
            return apply(was, tr(k->name), text);
        }
        if (v == "switch") {
            if (const std::string id = askSwitch(at, *e); !id.empty()) apply(was, tr(L"Upgrade"), withSwitch(was, *e, std::stoi(id), 1));
            return;
        }
        if (v.starts_with("state:")) {
            std::string one = v.substr(6);
            if (one == "order" || one == "animation") one = askList(at, one == "order", "");
            auto all = statesOf(e->s.front());
            if (!one.empty()) all.push_back(one), setStates(was, e, all);
            return;
        }
        addCondition(was, e, "condition", v);
    }
    void addCondition(const std::string& was, const EffectPtr& e, const std::string& key, const std::string& item) {
        const std::string t = newCondition(item);
        const Line* l = lineIn(e->s.front(), key);
        if (t.empty()) return;
        std::string now = stardraft::savedMtlFull(modSavedValues(), t);
        if (l) {
            Condition q;
            q.text = l->value, q.read();
            const auto root = mp::conditionParts(q.text);
            now = mp::withTerm(q.text, root && root->kind == PartKind::Group && !root->negated ? *root : q.whole(), termIn(q, t));
            if (!q.own) now = stardraft::savedMtlFull(modSavedValues(), now);
        }
        if (const std::string bad = mp::lineProblemOf(e->s.front().name, key, now); !bad.empty()) return setMessage(trMessage(bad));
        apply(was, tr(L"Condition"), withAll(was, *e, key, now));
    }
    void plus(Flow& f, const std::wstring& tip, std::function<void(draw::Rect)> click) {
        const draw::Rect r = place(f, scale(20));
        kitpaint::drawIconFace(*c_, r, UiIcon::Add, kitpaint::Tone::Normal, false, over(r));
        hit(r, [click = std::move(click), r] { click(r); }, tip);
    }

    // --- The cards ---
    // A card from y: its box, then what `body` paints in it (it returns the bottom). The buttons are there while the mouse is on it.
    struct Card {
        std::function<int(int x, int y, int right)> body;
        Menu menu;
        std::function<void()> duplicate, remove, reset, go;  // (go: a click does this, and it has nothing to change)
        draw::Color color = kAccent;
    };
    int card(int x0, int y, int w, const Card& k) {
        const int right = x0 + w, inside = x0 + blockrows::textX(), top = y + blockrows::pad(), end = right - scale(k.duplicate ? 66 : 36);
        const size_t first = hits_->size();
        sentence_ = true;
        c_->pushClip({0, 0, 0, 0});
        const int bottom = k.body(inside, top, end) + blockrows::pad();
        c_->popClip();
        const draw::Rect head{x0, y, right, bottom};
        if (head.bottom > 0 && head.top < v_->height()) {  // (a card out of the view keeps its places for Tab)
            hits_->erase(hits_->begin() + std::ptrdiff_t(first), hits_->end());
            blockrows::Face face;
            face.hot = over(head), face.dim = inherit_, face.color = k.color, face.grip = false;  // (their order means nothing: no drag)
            blockrows::drawFace(*c_, blockrows::toRect(head), face);
            const draw::Rect row = blockrows::actionLine(blockrows::toRect(head));
            struct Act {
                const std::function<void()>& run;
                UiIcon icon;
                std::wstring tip;
                kitpaint::Tone tone;
            };
            std::vector<Act> acts;
            if (k.duplicate) acts.push_back({k.duplicate, UiIcon::Duplicate, tr(L"Duplicate"), kitpaint::Tone::Normal});
            if (k.reset) acts.push_back({k.reset, UiIcon::Undo, tr(L"Reset to mod value"), kitpaint::Tone::Normal});
            else if (k.remove) acts.push_back({k.remove, UiIcon::Delete, tr(L"Delete"), kitpaint::Tone::Danger});
            for (size_t i = 0; face.hot && i < acts.size(); ++i) {
                const draw::Rect r = kitpaint::rowActionRect(row, int(i), int(acts.size()));
                kitpaint::drawIconFace(*c_, r, acts[i].icon, acts[i].tone, false, over(r));
                hit(r, acts[i].run, acts[i].tip), hits_->back().hover = true;
            }
            k.body(inside, top, end);
        }
        if (k.go) hits_->erase(hits_->begin() + std::ptrdiff_t(first), hits_->end()), hit(head, k.go, tr(L"Mod settings"));  // (its chips change nothing: no wheel, menu or Tab)
        sentence_ = false;
        if (k.menu) hits_->push_back({head, nullptr, L"", nullptr, k.menu});
        return bottom + blockrows::listGap() + scale(4);
    }
    Flow sentenceFlow(int x, int y, int right) const { return {x, x, right, y}; }
    // The lines of the parts that the sentence cannot show: a unit list, a condition or a state with a problem, and a list of units that a later one replaces.
    void otherLines(Flow& f, const Effect& e) {
        for (const Sec& s : e.s) {
            const std::string main = e.aura ? "source_unit" : "units";
            for (const Line& l : s.lines) {
                const bool own = shared(l.key) || l.key == main || l.key == "source_condition" || l.key == "target_condition" || l.key == "radius" || l.key == "affected_players" || l.key == "overlay" || l.key == "underlay";
                const bool again = own && l.key != "state" && lineIn(s, l.key) != &l, bad = own && !mp::lineProblemOf(s.name, l.key, l.value).empty();
                if (!again && !bad) continue;
                const modset::Key* k = modset::keyOf(s.name, l.key);
                const std::wstring label = k ? tr(k->name) : widen(l.key);
                const Set set = [this, l, label](const std::string& was, const std::string& v) { apply(was, label, mp::withLineValue(was, l.line, v)); };
                badLine(f, s, l, label, lineMenu(s, l, label, set, [this, l, label] { apply(ini(), label, mp::withoutLine(ini(), l.line)); }));
            }
        }
    }
    // The words between the values of a list: "a, b and c".
    void values(Flow& f, const EffectPtr& e) {
        const Sec& s = e->s.front();
        std::vector<const Line*> all;
        for (const Line& l : s.lines)
            if (const modset::Key* k = modset::keyOf(s.name, l.key); !k || std::any_of(modset::effects().begin(), modset::effects().end(), [&](const modset::Key& o) { return l.key == o.key; }) || l.key.starts_with("player_color")) all.push_back(&l);
        if (all.empty()) pick(f, tr(L"Select effect"), [this, e](draw::Rect r) { e->aura ? addToAura(e, r) : addTo(e, r, true); }, tr(L"Effect"));
        std::wstring before;
        for (size_t k = 0; k < all.size(); ++k) {
            if (k) say(f, k + 1 == all.size() ? std::wstring(tr(L"and")) : std::wstring(L","));
            seen(all[k]->line, f.y);
            value(f, s, *all[k], &before, false);
            if (e->aura && modset::notInAura(all[k]->key)) say(f, tr(L"(does nothing in an aura)"));
        }
    }
    int effectBody(const EffectPtr& e, int x, int y, int right) {
        Flow f = sentenceFlow(x, y, right);
        for (const Sec& s : e->s) {
            seen(s.line, y);
            for (const Line& l : s.lines)
                if (shared(l.key)) seen(l.line, y);
        }
        units(f, e, "units", tr(L"Units"));
        if (!e->table()) values(f, e);
        when(f, e);
        if (e->table()) say(f, tr(L"by level of")), upgradeChip(f, e);
        plus(f, tr(L"Add effect or condition"), [this, e](draw::Rect r) { addTo(e, r, true); });
        otherLines(f, *e);
        const int bottom = f.y + blockrows::lineH();
        return e->table() ? table(e, x, bottom + scale(6), right) : bottom;
    }
    // A value for each level: a row for each section, a column for each value.
    int table(const EffectPtr& e, int x, int y, int right) {
        const std::vector<std::string> keys = valueKeys(*e);
        const int level = scale(96), least = scale(118), most = scale(190), room = right - x - level;
        const int fit = std::max(1, room / least);
        for (size_t from = 0; from < keys.size() || !from; from += size_t(fit)) {  // (more values than fit: another table under it)
            const size_t to = std::min(keys.size(), from + size_t(fit));
            const int each = std::min(most, room / std::max(1, int(to - from)));
            const auto head = [&](int left, int width, const std::wstring& t) { c_->text({left, y, left + width - scale(8), y + scale(20)}, t, kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis); };
            head(x, level, tr(L"Level"));
            for (size_t k = from; k < to; ++k) {
                const modset::Key* key = modset::keyOf(e->s.front().name, keys[k]);
                const int left = x + level + int(k - from) * each;
                const std::wstring name = key ? tr(key->name) : widen(keys[k]);
                head(left, each, name);
                const draw::Rect r{left, y, left + each - scale(8), y + scale(20)};
                const auto gone = [this, e, one = keys[k], name] { apply(ini(), name, withAll(ini(), *e, one, std::nullopt)); };
                closeButton(r, gone, tr(L"Remove"));
                hits_->push_back({r, nullptr, L"", nullptr, [this, gone, name](draw::Point p) { showMenu(p, {menuItem(tr(L"Delete"), UiIcon::Delete, gone)}, name); }});
            }
            y += scale(20);
            for (size_t row = 0; row < e->s.size(); ++row) {
                const Sec& s = e->s[row];
                c_->fill({x, y, right, y + 1}, kBorder);
                y += scale(3);
                Flow f{x, x, x + level - scale(4), y};
                const auto gone = [this, s] { apply(ini(), tr(L"Level"), mp::withoutSection(ini(), s)); };
                levelChip(f, e, row, row ? e->levels[row - 1].from + 1 : 0, row + 1 < e->s.size() ? e->levels[row + 1].from - 1 : 255, gone);
                if (const mp::EffectLevels& at = e->levels[row]; at.to < 0) say(f, tr(L"or higher"));
                else if (at.to > at.from) say(f, tr(L"to ") + std::to_wstring(at.to));
                int bottom = f.y;
                for (size_t k = from; k < to; ++k) {
                    const int left = x + level + int(k - from) * each;
                    Flow cell{left, left, left + each - scale(6), y};
                    bool any = false;
                    for (const Line& l : s.lines)
                        if (l.key == keys[k]) any = true, seen(l.line, y), value(cell, s, l, nullptr, true);
                    if (!any) {
                        const modset::Key* key = modset::keyOf(s.name, keys[k]);
                        if (!e->levels[row].from && keys[k] == "set_unit_id") say(cell, L"\x2014");  // (nothing changes a unit at level 0)
                        else pick(cell, L"\x2014", [this, s, key](draw::Rect at) {
                            const std::string was = ini();
                            if (const auto v = key ? askValue(at, *key, s.name, unitsOf(s)) : std::nullopt) apply(was, tr(key->name), mp::withNewLine(was, s, key->key, *v));
                        }, tr(L"Not set"));
                    }
                    bottom = std::max(bottom, cell.y);
                }
                y = bottom + blockrows::lineH() + scale(2);
            }
            if (to >= keys.size()) break;
            y += scale(8);
        }
        Flow f = sentenceFlow(x, y, right);
        plus(f, tr(L"Add level"), [this, e](draw::Rect) { addLevel(e); });
        return y + blockrows::lineH();
    }
    void addLevel(const EffectPtr& e) {  // (a copy of the highest level)
        const int level = e->levels.back().from + 1;
        if (level <= 255) apply(ini(), tr(L"Add level"), mp::withNewSection(ini(), upgradeName(e->upgrade, level), valuesIn(e->s.back()), e->s.back().line));
    }
    int auraBody(const EffectPtr& e, int x, int y, int right) {
        const Sec& s = e->s.front();
        Flow f = sentenceFlow(x, y, right);
        seen(s.line, y);
        for (const Line& l : s.lines) seen(l.line, y);
        const auto good = [&](const char* key) {
            const Line* l = lineIn(s, key);
            return l && mp::lineProblemOf(s.name, key, l->value).empty() ? l : nullptr;
        };
        const auto setOf = [this](const Line& l, const std::wstring& label) -> Set { return [this, l, label](const std::string& was, const std::string& v) { apply(was, label, mp::withLineValue(was, l.line, v)); }; };
        units(f, e, "source_unit", tr(L"From units"));
        if (const Line* l = good("affected_players")) {
            say(f, tr(L"make units of"));
            std::wstring text;
            for (const std::string& t : modset::parts(l->value)) text += (text.empty() ? L"" : L", ") + (modset::numberOf(t) == 13 ? std::wstring(tr(L"Owner")) : modset::playerName(modset::numberOf(t)));
            pick(f, text, [this, now = l->value, set = setOf(*l, tr(L"Players"))](draw::Rect at) {
                const std::string was = ini();
                if (const auto v = askKind(at, modset::Kind::Players, tr(L"Players"), now, "", "")) set(was, *v);
            }, widen(l->key + " = " + l->value));
        }
        if (const Line* l = good("radius")) {
            const bool circle = l->value.starts_with("bw_circle"), square = l->value.starts_with("square");
            const std::string n = modset::trimmed(l->value.substr(circle ? 9 : square ? 6 : 0));
            const Set set = setOf(*l, tr(L"Radius"));
            say(f, tr(L"in a"));
            const auto shapes = [] { return std::vector<ListPickItem>{{tr(L"circle"), L"", "bw_circle"}, {tr(L"square"), L"", "square"}}; };
            choice(f, tr(circle ? L"circle" : L"square"), {tr(L"Shape"), shapes, circle ? "bw_circle" : "square", [set, n](const std::string& was, const std::string& v) { set(was, v + " " + n); }}, widen(l->key + " = " + l->value));
            say(f, tr(L"of"));
            Num num;
            num.now = std::max(0, modset::numberOf(n)), num.max = 0xFFFF, num.shown = {32, 2, L"tiles", 8}, num.quiet = true;
            numberChip(f, num, tr(L"Radius"), [set, form = std::string(circle ? "bw_circle " : square ? "square " : "")](const std::string& was, std::optional<long long> v) {
                if (v) set(was, form + std::to_string(*v));
            }, widen(l->key + " = " + l->value));
            say(f, tr(L"tiles"));
        }
        values(f, e);
        bool any = false;
        for (const char* key : {"target_condition", "source_condition"}) {
            if (!good(key)) continue;
            const bool source = key[0] == 's';
            const bool saved = savedOnly(good(key)->value);  // ("while Easy mode is on")
            say(f, saved ? tr(any ? L"and while" : L"while") : tr(any ? source ? L"and while source" : L"and while target" : source ? L"while source" : L"while target"));
            any = true;
            conditionOf(f, e, key, tr(source ? L"Source condition" : L"Target condition"), true);
        }
        for (const char* key : {"overlay", "underlay"})
            if (const Line* l = good(key)) {
                const bool above = key[0] == 'o';
                const std::wstring label = tr(above ? L"Image above unit" : L"Image below unit");
                say(f, L","), say(f, tr(L"with"));
                const std::string sized = l->value.starts_with("with_dat_size") ? "with_dat_size " : "";
                const int id = modset::numberOf(modset::trimmed(l->value.substr(sized.empty() ? 0 : sized.size() - 1)));
                const Set set = setOf(*l, label);
                const auto gone = [this, l = *l, label] { apply(ini(), label, mp::withoutLine(ini(), l.line)); };
                if (id >= 0 && id < datEntries("images")) {
                    const draw::Rect r = place(f, scale(24));
                    c_->pushClip(r), modSettingDrawImage(*c_, id, r), c_->popClip();
                }
                choice(f, entryText("images", id), {label, [] { return ::entryItems("images"); }, std::to_string(id), [set, sized](const std::string& was, const std::string& v) { set(was, sized + v); }}, widen(l->key + " = " + l->value), "", -1, gone, lineMenu(s, *l, label, set, gone));
                say(f, tr(above ? L"above them" : L"below them"));
            }
        if (!inherit_) plus(f, tr(L"Add effect or condition"), [this, e](draw::Rect at) { addToAura(e, at); });
        otherLines(f, *e);
        return f.y + blockrows::lineH();
    }
    void addToAura(const EffectPtr& e, draw::Rect at) {
        const std::string was = ini(), section = "aura";
        std::vector<ListPickItem> items;
        const std::vector<std::string> have = valueKeys(*e);
        for (const modset::Key& k : modset::keysOf(section)) {
            const std::string key = k.key;
            const bool cond = key.ends_with("condition");  // (one more goes beside the one that is there)
            if (modset::notInAura(key)) continue;
            if (!cond && std::find(have.begin(), have.end(), key) != have.end()) continue;
            items.push_back({key == "source_condition" ? tr(L"Source condition") : key == "target_condition" ? tr(L"Target condition") : tr(k.name), tr(cond ? L"Condition" : L"Effect"), key});
        }
        for (ListPickItem& i : savedItems()) items.push_back(std::move(i));
        std::string key;
        if (!modSettingPick(*v_, at, tr(L"Effect"), items, "", key)) return;
        if (savedOf(key)) return addCondition(was, e, "source_condition", key);
        if (key.ends_with("condition")) {
            std::string item;
            if (modSettingPick(*v_, at, tr(L"Condition"), conditionItems(), "", item)) addCondition(was, e, key, item);
            return;
        }
        const modset::Key* k = modset::keyOf(section, key);
        if (const auto v = k ? askKind(at, k->kind, tr(k->name), "", section, key) : std::nullopt) apply(was, tr(k->name), withAll(was, *e, key, *v));
    }
    Menu effectMenu(const EffectPtr& e, const std::wstring& title, int line) {
        return [this, e, title, line](draw::Point at) {
            std::vector<stardraft::kit::MenuItem> items;
            if (e->from) items.push_back(modItem(line)), items.push_back(menuLine());
            if (!e->aura) items.push_back(menuItem(tr(L"Add level"), UiIcon::Add, [this, e] { addLevel(e); }, !e->levels.front().always && e->levels.back().from < 255));
            items.push_back(menuItem(tr(L"Duplicate"), UiIcon::Duplicate, copyOf(e, title)));
            if (e->over) items.push_back(menuItem(tr(L"Reset"), UiIcon::Undo, resetOf(e, title)));
            const auto gone = goneOf(e, title);
            items.push_back(menuLine()), items.push_back(menuItem(tr(L"Delete"), UiIcon::Delete, gone, gone != nullptr));
            showMenu(at, std::move(items), title);
        };
    }
    std::function<void()> copyOf(const EffectPtr& e, const std::wstring& title) {
        return [this, e, title] {
            std::string now = ini();
            int last = 0;
            for (const Sec& s : e->s) last = std::max(last, s.line);
            for (size_t k = e->s.size(); k-- > 0;) now = mp::withNewSection(now, e->s[k].name, valuesIn(e->s[k]), last);
            apply(ini(), title, now);
        };
    }
    std::function<void()> goneOf(const EffectPtr& e, const std::wstring& title) {
        if (e->aura && e->from) return nullptr;
        if (fixed(*e)) return nullptr;  // (without it the mod's would count again: Reset does that)
        return [this, e, title] { apply(ini(), title, withoutEffect(ini(), *e)); };
    }
    std::function<void()> resetOf(const EffectPtr& e, const std::wstring& title) {
        return [this, e, title] {
            std::string now = ini();
            const auto all = sections();
            for (size_t k = all.size(); k-- > 0;)  // (all effects of the upgrade: the mod's are there or not as a whole)
                if (int u = 0, l = 0; upgradeOf(all[k].name, u, l) && u == e->upgrade) now = mp::withoutSection(now, all[k]);
            apply(ini(), title, now);
        };
    }
    static std::string firstUnits(const Sec& s, const char* key) {
        const Line* l = lineIn(s, key);
        return l ? l->value : "";
    }

public:
    int unitEffects(int x0, int y, int w) {
        const std::vector<Sec>& all = sections();
        struct Item {
            EffectPtr e;
            int place;
        };
        std::vector<Item> list;
        for (const mp::EffectCard& c : mp::effectCards(all)) {
            auto e = std::make_shared<Effect>();
            int first = 1 << 30;
            for (const size_t k : c.at) e->s.push_back(all[k]), e->levels.push_back(mp::effectLevels(all, k)), first = std::min(first, all[k].line);
            e->upgrade = c.upgrade, e->from = inherited(first), e->over = !e->from && inMod(c.upgrade);
            list.push_back({std::move(e), placeOf(first)});
        }
        std::stable_sort(list.begin(), list.end(), [](const Item& a, const Item& b) { return a.place < b.place; });
        for (const Item& i : list) {
            const EffectPtr& e = i.e;
            const auto first = modset::parts(firstUnits(e->s.front(), "units"));
            const std::wstring title = first.empty() ? tr(L"Unit effects") : unitText(modset::numberOf(first[0]));
            Card k;
            k.body = [this, e](int x, int top, int right) { return effectBody(e, x, top, right); };
            k.menu = effectMenu(e, title, e->s.front().line), k.remove = goneOf(e, title), k.duplicate = copyOf(e, title);
            if (e->over) k.reset = resetOf(e, title);
            inherit_ = e->from;
            y = card(x0, y, w, k);
        }
        inherit_ = false;
        return addButton(x0, y + scale(4), tr(L"Add effect"), [this](draw::Rect at) {
            const std::string was = ini();
            std::set<std::string> picked;
            if (!modSettingPickMore(*v_, at, tr(L"Units"), unitItems(false), picked) || picked.empty()) return;
            std::vector<ListPickItem> items;
            for (const modset::Key& k : modset::keysOf("upgrade"))
                if (!shared(k.key)) items.push_back({tr(k.name), L"", k.key});
            std::string key;
            if (!modSettingPick(*v_, at, tr(L"Effect"), items, "", key)) return;
            const modset::Key* k = modset::keyOf("upgrade", key);
            std::set<int> units;
            for (const std::string& p : picked) units.insert(modset::numberOf(p));
            const auto v = k ? askValue(at, *k, "upgrade.0.level.0", units) : std::nullopt;
            if (!v) return;
            int upgrade = alwaysUpgrade(-1), level = 0;
            if (key == "set_unit_id") {  // (mtl changes a unit only when its player gets the level)
                std::string id;
                if (!modSettingPick(*v_, at, tr(L"Upgrade"), upgradeItems(), "", id)) return;
                upgrade = std::stoi(id), level = 1;
            }
            const std::vector<std::pair<std::string, std::string>> values = {{"units", numbersOf(picked)}, {key, *v}};
            apply(was, tr(L"Add effect"), d_.below() && inMod(upgrade) ? withSectionOf(mp::withUpgradeOf(*d_.below(), was, upgrade), upgrade, upgradeName(upgrade, level), values) : mp::withNewSection(was, upgradeName(upgrade, level), values, d_.below() ? lastOwn(was) : -1));
        });
    }
    int auras(int x0, int y, int w) {
        std::vector<EffectPtr> list;
        const auto add = [&](const Sec& s, bool from) {
            auto e = std::make_shared<Effect>();
            e->s = {s}, e->levels = {{true, 0, -1}}, e->aura = true, e->from = from;
            list.push_back(std::move(e));
        };
        for (const Sec& s : sections())
            if (s.name == "aura") add(s, false);
        if (d_.below())
            for (const Sec& s : mods_)
                if (s.name == "aura") add(s, true);
        for (const EffectPtr& e : list) {
            const Sec& s = e->s.front();
            const auto first = modset::parts(firstUnits(s, "source_unit"));
            const std::wstring title = first.empty() ? tr(L"Aura") : unitText(modset::numberOf(first[0]));
            Card k;
            k.body = [this, e](int x, int top, int right) { return auraBody(e, x, top, right); };
            inherit_ = e->from;
            if (e->from) k.go = [line = s.line] { modSettingsGo(line); };  // (the mission adds to it, and cannot change it)
            else k.menu = effectMenu(e, title, s.line), k.remove = goneOf(e, title), k.duplicate = copyOf(e, title);
            y = card(x0, y, w, k);
        }
        inherit_ = false;
        return addButton(x0, y + scale(4), tr(L"Add aura"), [this](draw::Rect at) {
            const std::string was = ini();
            std::set<std::string> units;
            if (!modSettingPickMore(*v_, at, tr(L"From units"), unitItems(true), units) || units.empty()) return;
            std::vector<ListPickItem> items;
            for (const modset::Key& k : modset::effects())
                if (!modset::notInAura(k.key)) items.push_back({tr(k.name), L"", k.key});
            std::string key;
            if (!modSettingPick(*v_, at, tr(L"Effect"), items, "", key)) return;
            const modset::Key* k = modset::keyOf("aura", key);
            if (const auto v = k ? askKind(at, k->kind, tr(k->name), "", "aura", key) : std::nullopt)
                apply(was, tr(L"Add aura"), mp::withNewSection(was, "aura", {{"source_unit", numbersOf(units)}, {"radius", "bw_circle 128"}, {"affected_players", "13"}, {key, *v}}, d_.below() ? lastOwn(was) : -1));
        });
    }

private:
    // The last section of the mission's own part of the text (-1: none).
    int lastOwn(const std::string& text) const {
        int out = -1;
        for (const Sec& s : mp::sections(text))
            if (!inherited(s.line)) out = std::max(out, s.line);
        return out;
    }
