// The Requirements section's paint and clicks (portable, core.inc): one list's rows on a Data form (Units, Upgrades,
// Tech Data, Orders), drawn on a draw::Canvas with the arithmetic the Windows form had. The model (the ways, the steps,
// each change to a list) is in views_data_requirements.inc. The program's parts come in through
// RequirementsPaintHost: the Win32 program's implementation is in data_extras.inc (its kit faces: the value box with its
// icon, the link button, the remove cross, the list picker, the click areas). The host must live as long as the click
// areas it makes: their actions run after the paint.

// The list picker's option (a searchable popover): its label, its value, and the icon it shows.
struct ListPickItem {
    std::wstring label, section;
    std::string value;
    std::string iconDat;  // "units", "weapons", ...: drawn with that entry's icon
    int icon = -1;
    std::wstring detail;  // gray after the label, and found by the search too (a command's own name)
    std::wstring more;  // other words that the search finds it by (a unit's other names: unitSearchNames); not shown
    std::string kind;   // what the entry is ("units", "players", "strings", ...): the list's search says it (listPickCue)
    // An entry that adds what is typed ("New variable..."): the value that the search's text gives ("": none). While something is
    // typed, the entry is the last row, "New variable "score"", unless another entry has that value.
    std::function<std::string(const std::string& typed)> fromSearch;
    std::wstring searchLabel;  // the words before what is typed (empty: the label's, without its dots)
    bool typedNumber = false;  // a typed number or text in quotes selects this entry, not one that has it in its name
    bool fresh = false;  // an update added it and the user never used it: it has a dot (TRG-251)
};
// The row of an entry with a number (a unit type, a .dat entry, a location, a switch) in the trigger lists: "0 • Terran
// Marine" (TRG-231). The name is translated here: the list looks a whole row up, and a row with its number is in no table.
inline std::wstring numberedLabel(int n, const std::wstring& name) { return std::to_wstring(n) + L" \x2022 " + tr(name); }
// The name in such a row, without its number.
inline std::wstring unnumberedLabel(const std::wstring& label) {
    const size_t digits = label.find_first_not_of(L"0123456789");
    return digits && digits != std::wstring::npos && label.compare(digits, 3, L" \x2022 ") == 0 ? label.substr(digits + 3) : label;
}

// --- The rows that every list of units, players, locations and switches has (docs/dev/PATTERNS.md, "Menus and pickers") ---
inline ListPickItem ofKind(ListPickItem it, const std::string& kind) { return it.kind = kind, it; }
// A unit type: its picture, its number and its name. Found by each of its names (TRG-239).
inline ListPickItem unitRow(int u, const std::wstring& section = L"") {
    return {numberedLabel(u, unitDisplayName(u)), section, std::to_string(u), "units", u, L"", unitSearchNames(u), "units"};
}
// Rows of unit types in the order of the Units palette, under its headings. The rows that are no unit type (None, a group)
// stay first; a unit that the palette does not have comes last. No open map: the order they have.
inline std::vector<ListPickItem> unitRowsInSections(std::vector<ListPickItem> items) {
    const std::vector<PaletteUnit> palette = paletteUnits(appState());
    if (palette.empty()) return items;
    std::map<int, std::pair<int, const std::wstring*>> place;
    for (const PaletteUnit& u : palette) place.emplace(u.value, std::pair{int(place.size()), &u.section});
    const auto placeOf = [&](const ListPickItem& it) {
        if (it.kind != "units") return -1;
        const auto at = place.find(std::atoi(it.value.c_str()));
        return at == place.end() ? int(place.size()) : at->second.first;
    };
    for (ListPickItem& it : items)
        if (it.kind == "units") {
            const auto at = place.find(std::atoi(it.value.c_str()));
            it.section = at == place.end() ? L"Other units" : *at->second.second;
        }
    std::stable_sort(items.begin(), items.end(), [&](const ListPickItem& a, const ListPickItem& b) { return placeOf(a) < placeOf(b); });
    return items;
}
// Every unit type of the open map.
inline std::vector<ListPickItem> unitRows() {
    std::vector<ListPickItem> items;
    for (const PaletteUnit& u : paletteUnits(appState())) items.push_back(unitRow(u.value, u.section));
    return items;
}
// A player (0: Player 1), the same in every list: its color and its name; Player 12 is the neutral player.
uint32_t playerRgba(int owner, uint8_t alpha);  // (map_scene.inc)
inline std::wstring playerLabel(int p) { return tr(L"Player ") + std::to_wstring(p + 1) + (p == 11 ? tr(L" (neutral)") : L""); }
inline draw::Color playerSwatch(int p) {
    const uint32_t c = playerRgba(std::min(p, 11), 0) >> 8;
    return draw::rgb(int(c >> 16 & 255), int(c >> 8 & 255), int(c & 255));
}
inline ListPickItem playerRow(int p, const std::string& value) { return {playerLabel(p), L"", value, "players", p, L"", L"", "players"}; }
inline ListPickItem playerRow(int p) { return playerRow(p, std::to_string(p)); }
// A choice of a list of players and groups of players, by its English name ("Player 1", "All players").
inline ListPickItem playerOrGroupRow(const std::string& name, const std::wstring& label, const std::string& value) {
    const int n = name.rfind("Player ", 0) == 0 ? std::atoi(name.c_str() + 7) : 0;
    return n >= 1 && n <= 12 ? playerRow(n - 1, value) : ofKind({label, L"", value}, "players");
}
inline stardraft::kit::DropdownItem playerItem(int p) { return {playerLabel(p), -1, -1, playerSwatch(p)}; }
inline std::vector<stardraft::kit::DropdownItem> playerDropdownItems(int count = 12) {
    std::vector<stardraft::kit::DropdownItem> items;
    for (int p = 0; p < count; ++p) items.push_back(playerItem(p));
    return items;
}

// The section's columns in pixels (scaled by the program): the label's left edge and width, a row's height, and the
// column's right edge.
struct RequirementLayout {
    int x0 = 0, labelW = 0, rowH = 0, colRight = 0;
};

class RequirementsPaintHost {
public:
    virtual ~RequirementsPaintHost() = default;
    virtual draw::Canvas& canvas() = 0;  // what the section draws on
    virtual Requirements& reqs() = 0;    // the game's lists and the project's edits
    virtual void edited() = 0;           // a list changed
    virtual bool hot(draw::Rect r) = 0;  // the mouse is over r
    // A click area: `click` (may be null) on a click, the tip, and the hand cursor (else the arrow).
    virtual void hit(draw::Rect r, std::function<void()> click, const std::wstring& tip, bool hand) = 0;
    // A list picker of `items` under `box`: true with the value picked in `out`.
    virtual bool choose(const std::wstring& prompt, std::vector<ListPickItem> items, const std::string& current, draw::Rect box, std::string& out) = 0;
    virtual bool stepping() const = 0;  // the wheel over a dropdown runs `choose`: it gives the next item, with no list
    // The entries of a value kind ("units", "weapons", ...) for the value picker.
    virtual std::vector<ListPickItem> valueItems(const char* kind) = 0;
    // A dropdown face for a step's name; `click` gets its box.
    virtual void pickBox(draw::Rect r, const std::wstring& text, bool changed, std::function<void(draw::Rect)> click) = 0;
    // A dropdown face for a step's value (its name and icon, the entry's open button); `click` gets its box.
    virtual void valueBox(draw::Rect r, const char* kind, int v, std::function<void(draw::Rect)> click) = 0;
    // A number with its arrows; `set` gets the new one.
    virtual void numberBox(draw::Rect r, const std::string& id, int v, int min, int max, std::function<void(int)> set) = 0;
    // The list's heading and ways, and a step's row before its parts (drag, right button) and after them (what shows under
    // the mouse).
    virtual void listArea(draw::Rect r, int kind, int entry) = 0;
    virtual void stepRow(draw::Rect row, int kind, int entry, int step) = 0;
    virtual void stepRowEnd(draw::Rect row, int kind, int entry, int step) = 0;
    virtual void stepRowsEnd(int kind) = 0;
    // A small button in a row ("Add a step"); returns its right edge.
    virtual int linkButton(int x, int y, int h, const std::wstring& text, std::function<void()> click) = 0;
    // A rectangle filled with `c` at `alpha` (the program's alpha fill).
    virtual void fillAlpha(draw::Rect r, draw::Color c, uint8_t alpha) = 0;
};

// Picks a step: the opcodes, then "End of the level's list". `then` gets the new step. The steps
// of an upgrade's levels are only for an upgrade; the wheel leaves the end of a level's list alone (a list with a wrong end
// cannot be saved).
void requirementPickOp(RequirementsPaintHost& h, draw::Rect box, int kind, uint16_t current, std::function<void(RequirementOp)> then) {
    if (h.stepping() && current == 0xFFFF) return;
    const bool upgrade = Requirements::kind(kind).dat == "upgrades";
    std::vector<ListPickItem> items;
    for (const std::wstring& section : requirementSections()) {
        if (section == L"Upgrade levels" && !upgrade && requirementOpSection(current) != section) continue;
        auto add = [&](const std::wstring& name, uint16_t op) {
            if (requirementOpSection(op) == section) items.push_back({name, tr(section), std::to_string(op)});
        };
        for (const auto& d : Requirements::ops()) add(widen(d.name), d.op);
        if (h.reqs().mod())
            for (const auto& d : Requirements::modOps()) add(widen(d.name), d.op);
        if (!h.stepping()) add(L"End of the level's list", 0xFFFF);
    }
    std::string picked;
    if (!h.choose(L"Step", items, std::to_string(requirementPickerCurrent(current)), box, picked)) return;
    const uint16_t op = uint16_t(std::stoul(picked));
    then({op, 0, uint16_t(op == 0xFF40 ? 1 : 0)});
}

// A thin bar, how much of the game's room is used, with the numbers beside it.
int requirementCapacityBar(RequirementsPaintHost& h, const RequirementLayout& l, int y, size_t used, size_t room, const std::wstring& what) {
    draw::Canvas& c = h.canvas();
    const bool over = used > room;
    wchar_t num[64];
    std::swprintf(num, 64, L"%zu / %zu bytes", used, room);
    const int numW = c.measure(num);
    draw::Rect r{l.x0, y + l.rowH / 2 - scale(2), l.colRight - numW - scale(12), y + l.rowH / 2 + scale(2)};
    h.fillAlpha(r, kBorder, 255);
    draw::Rect f = r;
    f.right = r.left + int((r.right - r.left) * std::min<double>(1.0, double(used) / double(std::max<size_t>(1, room))));
    h.fillAlpha(f, over ? kBad : kAccent, 255);
    draw::Rect t{r.right + scale(12), y, l.colRight, y + l.rowH};
    c.text(t, num, over ? kBad : kDim, draw::kMiddle | draw::kRight);
    h.hit({l.x0, y, l.colRight, y + l.rowH}, nullptr,
          (what.ends_with(L".") ? what : what + L".") + (over ? tr(L" The total is more than the game has room for. Build stops.") : L""), false);
    return y + l.rowH;
}

// One list of an entry: its heading, the four ways, the steps, the add link and the memory bar. Returns the next y.
int paintRequirementList(RequirementsPaintHost& h, const RequirementLayout& l, int k, int entry, int y) {
    draw::Canvas& c = h.canvas();
    const RequirementList list = h.reqs().list(k, entry);
    const bool changed = h.reqs().changed(k, entry);
    static const wchar_t* titles[] = {L"Requirements to make", L"Requirements to research", L"Requirements to research",
                                      L"Requirements to use", L"Requirements"};
    const int top = y;
    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, titles[k], changed);
    h.listArea({l.x0, top, l.colRight, y + l.rowH}, k, entry);
    auto setList = [&h, k, entry](RequirementList n) {
        h.reqs().set(k, entry, std::move(n));
        h.edited();
    };
    const int mode = requirementWay(changed, list);  // the four ways
    {
        kitpaint::drawFieldLabel(c, {l.x0, y, l.x0 + l.labelW, y + l.rowH}, L"Use", changed);
        struct Way {
            const wchar_t* name;
            const wchar_t* tip;
        };
        const Way ways[] = {
            {L"Default", L"The game's list"},
            {L"Always", L"Nothing is needed: an empty list"},
            {L"Disabled", h.reqs().mod() ? L"No list: disabled entry" : L"No list: the entry's offset is 0, as EUD Editor's \"Do not use\". Not checked in the game yet."},
            {L"Custom", L"Your own steps. Change a step below, or click here to start from the game's list."},
        };
        int x = l.x0 + l.labelW;
        for (int w = 0; w < 4; ++w) {
            const int s = scale(14), tw = c.measure(ways[w].name);
            const draw::Rect r{x, y, x + s + scale(8) + tw + scale(4), y + l.rowH};
            const draw::Rect b{r.left, (r.top + r.bottom - s) / 2, r.left + s, (r.top + r.bottom - s) / 2 + s};
            kitpaint::drawRadioMark(c, b, mode == w, h.hot(r));
            const draw::Rect t{b.right + scale(8), r.top, r.right, r.bottom};
            c.text(t, ways[w].name, mode == w ? (w == kReqDefault ? kText : kGood) : h.hot(r) ? kText : kDim, draw::kMiddle);
            h.hit(r,
                  [&h, k, entry, w, mode, setList] {
                      RequirementList n;
                      if (requirementListForWay(w, mode, h.reqs().stock(k, entry), n)) setList(n);
                  },
                  ways[w].tip, true);
            x = r.right + scale(18);
        }
        y += l.rowH;
    }
    if (list.used) {  // the steps (Default and Always show them too: a change makes it Custom)
        const std::vector<int> levels = requirementLevels(list.ops);
        for (size_t i = 0; i < list.ops.size(); ++i) {
            const RequirementOp& r = list.ops[i];
            const int indent = scale(levels[i] ? 22 : 0);
            const bool end = r.op == 0xFFFF;
            const draw::Rect row{l.x0 - scale(18), y, l.colRight, y + l.rowH * (r.op == 0xFF40 ? 2 : 1)};
            h.stepRow(row, k, entry, int(i));
            const draw::Rect opBox{l.x0 + indent, y + scale(2), l.x0 + l.labelW - scale(12), y + l.rowH - scale(2)};
            h.pickBox(opBox, requirementOpName(r), false, [&h, k, entry, i](draw::Rect b) {
                requirementPickOp(h, b, k, h.reqs().list(k, entry).ops[i].op, [&h, k, entry, i](RequirementOp n) {
                    h.reqs().set(k, entry, requirementWithOp(h.reqs().list(k, entry), i, n));
                    h.edited();
                });
            });
            if (end) h.fillAlpha(opBox, kBg, 120);  // dimmed: it only closes a level's list
            if (const char* ak = requirementOpArgKind(r)) {
                const int v = requirementOpValue(r);
                const draw::Rect argBox{l.x0 + l.labelW, y + scale(2), l.x0 + l.labelW + scale(320), y + l.rowH - scale(2)};
                h.valueBox(argBox, ak, v, [&h, k, entry, i, ak](draw::Rect b) {
                    std::string picked;
                    const RequirementOp cur = h.reqs().list(k, entry).ops[i];
                    if (!h.choose(L"Value", h.valueItems(ak), std::to_string(requirementOpValue(cur)), b, picked)) return;
                    h.reqs().set(k, entry, requirementWithArg(h.reqs().list(k, entry), i, uint16_t(std::stoul(picked))));
                    h.edited();
                });
            }
            if (r.op == 0xFF40) {  // the number, under the unit
                y += l.rowH;
                kitpaint::drawFieldLabel(c, {l.x0 + indent + scale(8), y, l.x0 + l.labelW, y + l.rowH}, L"Number", false);
                h.numberBox({l.x0 + l.labelW, y + scale(2), l.x0 + l.labelW + scale(110), y + l.rowH - scale(2)}, "requirement " + std::to_string(k) + " " + std::to_string(entry) + " " + std::to_string(i), r.arg2, 0, 0xFFFF, [&h, k, entry, i](int n) {
                    RequirementList now = h.reqs().list(k, entry);
                    if (i >= now.ops.size() || now.ops[i].op != 0xFF40) return;
                    now.ops[i].arg2 = uint16_t(n);
                    h.reqs().set(k, entry, std::move(now));
                    h.edited();
                });
            }
            h.stepRowEnd(row, k, entry, int(i));
            y += l.rowH;
        }
        h.stepRowsEnd(k);
        const int ay = y;
        h.linkButton(l.x0, y, l.rowH, L"Add step", [&h, k, entry, ay, x0 = l.x0, rowH = l.rowH] {
            requirementPickOp(h, {x0, ay, x0 + scale(200), ay + rowH}, k, 0xFF03, [&h, k, entry](RequirementOp n) {
                h.reqs().set(k, entry, requirementWithNewStep(h.reqs().list(k, entry), n));
                h.edited();
            });
        });
    }
    y += l.rowH;
    if (h.reqs().mod()) return y + scale(14);  // (a mod's file has room)
    y = requirementCapacityBar(h, l, y, h.reqs().used(), Requirements::capacity(), L"Memory all requirement lists use together");
    return y + scale(14);
}
