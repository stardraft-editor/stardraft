// The side rail (portable, core.inc): moved from main.cpp. The workspace items (icon over label, top down) for the active
// tab, and the map pages' items; a click runs the item's command. The instance (gRail) is made in main.cpp, where the
// window is. The rail's hit list is the state the menus and the keys read (railItemId).

// Defined by the program (main_sdl.cpp and its sdl_*.inc files) until they move into the core.
void command(int id);
bool mapPageChangesFor(int id);  // map_pages.inc: the page of rail item `id` has changes that are not applied
void setWorkspace(Workspace w);
stardraft::EudProject* activeProject();
bool newPageCovers();  // (sdl_new_page.inc: the New page, or the start page over the open map, shows)

// The mark of a changed entry: a small green dot at (cx, cy).
void changedDotOn(stardraft::draw::Canvas& c, int cx, int cy) {
    const int r = scale(3);
    c.ellipse({cx - r, cy - r, cx + r + 1, cy + r + 1}, kGood, stardraft::draw::kNone);
}

// The rail is for projects (workspaces, Build); a tab that is just a map has none.
// It is wider when a label needs it (another language): the paint measures the labels, at 100 % (RailView::fitLabels).
int gRailLabels = 64;
int wsRailWidth() { return scale(gRailLabels); }
void shellRelayout();
void shellPost(std::function<void()> fn);
void setWorkspace(Workspace w);

struct WsHit {
    RECT r;
    int id;
    std::wstring name;  // for Report feedback
};
std::vector<WsHit> gWsHits;
int railItemId(size_t n) { return n < gWsHits.size() ? gWsHits[n].id : 0; }
int gWsHot = -1;

// The rail: the active tab's workspaces as icon + label, top down; Build (a project) or Make project (a
// map) at the bottom. A map tab shows only Map.

bool mapPageChangesFor(int id);  // map_pages.inc: the page of rail item `id` has changes that are not applied
int mapPageCommandOf(Workspace w) {
    return w == Workspace::Properties ? ID_SCEN_PROPS : w == Workspace::Players ? ID_SCEN_PLAYERS : w == Workspace::ClassicTriggers ? ID_SCEN_CLASSICTRIG
         : w == Workspace::ClassicSettings                                                     ? ID_SCEN_CLASSIC
                                                                                                : ID_WS_MAP + int(w);  // ID_WS_* follow the Workspace order
}

// The side bar's items for the active tab, in their order (Ctrl+1 to Ctrl+9 are their places; View > Workspaces lists
// them the same way). One order for a classic map and an EUD project, so each item has the same place: Map, Data,
// Triggers (a classic map: the classic triggers), then in a project whose map has them the classic triggers, Briefing,
// Assets, Map properties, and a project's Project (a Cosmonarchy map: Data as in a project, then Map data); last Help, in every tab and with no tab open (then it is the only
// item: the help window). An item that the tab's mode does not have is left out. Assets is the Files workspace
// (Workspace::Files). The map pages (Properties, Players, Map data, classic triggers) are on while their page shows.
struct RailItem {
    int id;
    UiIcon icon;
    const wchar_t* name;
    const wchar_t* tip;
    bool page;  // a map page (else a workspace)
    Workspace ws = Workspace::Map;
};
std::vector<RailItem> railItems() {
    const bool trigWs = commandInMode(ID_WS_TRIGGERS);
    const RailItem items[] = {
        {activeGameMod() ? ID_WS_PROJECT : 0, UiIcon::Mod, L"Mod", L"the Mod page: overview, unit effects, settings and maps", false, Workspace::Project},  // (a mod starts with its overview)
        {activeGameMod() ? ID_WS_BRIEFING : 0, UiIcon::Campaign, L"Campaign", L"the Campaign page: missions, maps and intros", false, Workspace::Briefing},
        {ID_WS_MAP, UiIcon::Map, L"Map", L"the Map workspace", false, Workspace::Map},
        {modTab() ? ID_WS_DATA : 0, UiIcon::DatUnits, L"Data", L"Data: the mod's units, weapons and flingy, with the changes for this map", false, Workspace::Data},  // (second, as in a project; then Map data)
        {ID_SCEN_CLASSIC, UiIcon::Data, modTab() ? L"Map data" : L"Data", modTab() ? L"Map data: the map's units, upgrades and technologies" : L"Data: the map's units, upgrades and technologies", true},
        {modTab() ? 0 : ID_WS_DATA, UiIcon::Data, L"Data", L"the Data workspace", false, Workspace::Data},
        {trigWs ? 0 : ID_SCEN_CLASSICTRIG, UiIcon::Triggers, L"Triggers", L"Classic triggers", true},
        {ID_WS_TRIGGERS, UiIcon::Triggers, L"Triggers", L"the Triggers workspace", false, Workspace::Triggers},
        {trigWs ? ID_SCEN_CLASSICTRIG : 0, UiIcon::Log, L"Classic", L"Classic triggers (the map's own triggers)", true},
        {activeGameMod() ? 0 : ID_WS_BRIEFING, UiIcon::Briefing, L"Briefing", L"the Briefing workspace", false, Workspace::Briefing},
        {activeGameMod() ? 0 : ID_WS_ELEMENTS, UiIcon::Effect, L"Elements", L"the Elements workspace: texts, icons, menus, pictures and effects", false, Workspace::Elements},
        {ID_WS_FILES, activeGameMod() ? UiIcon::Folder : UiIcon::Assets, activeGameMod() ? L"Files" : L"Assets", activeGameMod() ? L"the Files page: game and mod files" : L"the Assets workspace", false, Workspace::Files},
        {ID_WS_SCREENS, UiIcon::Screens, L"Screens", L"the Screens page: game menus, briefing rooms and panels", false, Workspace::Screens},
        {ID_SCEN_PROPS, UiIcon::Tag, L"Properties", L"Map properties: the title, size and tileset, players and forces", true},
        {activeGameMod() ? 0 : ID_WS_PROJECT, UiIcon::Project, L"Project", L"the Project page", false, Workspace::Project},  // after Properties: the classic map's order, then the project's own
        {ID_WS_AISCRIPTS, UiIcon::Flow, L"AI Scripts", L"the AI Scripts workspace: the map's own AI scripts", false, Workspace::AiScripts},  // (last: the others keep their Ctrl+number)
    };
    std::vector<RailItem> out;
    if (!gDocs.empty() && !newPageCovers())  // (the New page or the start page shows: no map's items, as with no map open)
        for (const RailItem& it : items)
            if (it.id && commandInMode(it.id)) out.push_back(it);
    out.push_back({ID_WS_HELP, UiIcon::Help, L"Help", L"Help: the documentation (also F1)", false, Workspace::Help});
    return out;
}
// View > Workspaces: the side bar's items with their keys (core/menu_model.inc).
std::vector<std::pair<int, std::wstring>> railMenuItems() {
    std::vector<std::pair<int, std::wstring>> out;
    for (const RailItem& it : railItems()) out.push_back({it.id, it.name});
    return out;
}

// The rail as a view (apps/common/view.h): its window is a view window (kViewClass) that shows gRail.
struct RailView final : stardraft::draw::View {
    std::wstring feedbackName(stardraft::draw::Point p) override { std::wstring t = tip(p); return t.empty() ? L"the workspace bar" : t; }
    void paint(stardraft::draw::Canvas& c) override {
        using stardraft::draw::Rect;
        const Rect rc{0, 0, width(), height()};
        const COLORREF acc = kAccent, accBg = kSel;
        c.fill(rc, kRail);
        if (!c.skin("barRail", rc)) c.fill({rc.right - 1, 0, rc.right, rc.bottom}, kBorder);
        gWsHits.clear();
        // One item: icon over label.
        const stardraft::draw::Font label = c.font({stardraft::draw::Face::Ui, -railLabelHeight()});
        fitLabels(c, label);
        auto item = [&](RECT r, UiIcon icon, const wchar_t* name, COLORREF color, COLORREF labelColor) {
            c.icon({r.left, r.top + scale(6), r.right, r.top + scale(30)}, int(icon), color, scale(16));
            // The label has the rail's whole width (fitLabels).
            const Rect at{scale(1), r.top + scale(30), rc.right - scale(2), r.bottom - scale(4)};
            const stardraft::draw::Font of = c.setFont(label);
            c.text(at, name, labelColor, stardraft::draw::kCenter | stardraft::draw::kMiddle | stardraft::draw::kEllipsis);
            c.setFont(of);
        };
        const int m = scale(6), itemH = scale(54);
        int y = scale(8);
        // Help, the last item: at the bottom of the side bar. A map page's item is on while its page shows; a dot: the page
        // has changes that are not applied. Each item's tip says its key (its place: Ctrl+1 to Ctrl+9).
        for (const RailItem& it : railItems()) {
            const bool isHelp = it.id == ID_WS_HELP;
            if (isHelp) y = std::max(y, int(rc.bottom) - scale(8) - itemH);
            RECT r{m, y, rc.right - m - 1, y + itemH};
            // (the Players and forces page is Map properties' tab: Properties is on)
            const Workspace page = gWorkspace == Workspace::Players ? Workspace::Properties : gWorkspace;
            const bool on = it.page ? page >= Workspace::Properties && mapPageCommandOf(page) == it.id : gWorkspace == it.ws,
                       hot = gWsHot == it.id;
            if (on || hot) c.roundBox(r, on ? accBg : kHot, on ? accBg : kHot, scale(9) / 2.0f);
            if (on) c.fill({0, r.top + scale(12), scale(3), r.bottom - scale(12)}, acc);
            item(r, it.icon, it.name, on ? acc : kText, on ? acc : kDim);
            if (it.page && mapPageChangesFor(it.id)) changedDotOn(c, r.right - scale(10), r.top + scale(10));
            const size_t n = gWsHits.size() + 1;
            gWsHits.push_back({r, it.id, std::wstring(tr(it.tip)) + (n <= 9 ? L" (Ctrl+" + std::to_wstring(n) + L")" : L"")});
            y += itemH + scale(4);
        }
        if (keys.shows(*this, int(gWsHits.size()))) paintFocusOutline(c, stardraft::draw::Rect(gWsHits[size_t(keys.at)].r));
    }
    bool mouse(const stardraft::draw::MouseEvent& e) override {
        using stardraft::draw::MouseKind;
        const POINT pt{e.pt.x, e.pt.y};
        switch (e.kind) {
        case MouseKind::Move: {
            int hot = -1;
            for (const auto& h : gWsHits)
                if (PtInRect(&h.r, pt)) hot = h.id;
            if (hot != gWsHot) {
                gWsHot = hot, invalidate();
                if (hot == ID_PROJ_COMPILE) setHint(tipKey(L"Build the map of the project with euddraft", ID_PROJ_COMPILE));
            }
            return true;
        }
        case MouseKind::Leave: gWsHot = -1, invalidate(); return true;
        case MouseKind::Down:
            if (e.button == 0) keys.pressed();  // (no outline after a click)
            return false;
        case MouseKind::Up:
            if (e.button != 0) return false;
            for (const auto& h : gWsHits)
                if (PtInRect(&h.r, pt)) {
                    command(h.id);
                    break;
                }
            return true;
        default: return false;
        }
    }
    std::wstring tip(stardraft::draw::Point p) override {  // (Report feedback names the item under the mouse)
        for (const auto& h : gWsHits)
            if (PtInRect(&h.r, POINT{p.x, p.y})) return h.name;
        return {};
    }
    // The keyboard: Tab goes through the items, top down (Up and Down too); Enter and Space open the item.
    ItemFocus keys;
    bool focusable() const override { return !gWsHits.empty(); }
    bool focusOnClick() const override { return false; }  // (a click leaves the keyboard where it is)
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool back) override { keys.enter(back, int(gWsHits.size())), invalidate(); }
    bool tabWithin(bool back) override { return keys.step(back, int(gWsHits.size())) && (invalidate(), true); }
    bool key(const stardraft::draw::KeyEvent& e) override {
        const int k = keys.index(int(gWsHits.size()));
        if (k < 0) return false;
        if (pressKey(e)) {
            const int id = gWsHits[size_t(k)].id;
            keys.keys = true;
            pressFromKeys([id] { command(id); });
            invalidate();
            return true;
        }
        if (e.down && !e.mods && (e.key == stardraft::draw::Key::Up || e.key == stardraft::draw::Key::Down)) {
            keys.move(e.key == stardraft::draw::Key::Up ? -1 : 1, int(gWsHits.size()));
            invalidate();
            return true;
        }
        return false;
    }
    std::wstring focusedItem() const override {
        const int k = keys.index(int(gWsHits.size()));
        return k < 0 ? std::wstring() : gWsHits[size_t(k)].name;
    }
    // The rail's width: 64 px, or what its longest label needs (at 100 %).
    void fitLabels(stardraft::draw::Canvas& c, stardraft::draw::Font label) {
        const stardraft::draw::Font of = c.setFont(label);
        int widest = 0;
        for (const RailItem& it : railItems()) widest = std::max(widest, c.measure(tr(it.name)));
        c.setFont(of);
        const int one = std::max(1, scale(100)), need = std::clamp(((widest + scale(3)) * 100 + one - 1) / one, 64, 140);
        if (need == gRailLabels) return;
        gRailLabels = need;
        shellPost([] { shellRelayout(); });
    }
    // The rail's labels: the UI font at 11/12 of its height.
    static int railLabelHeight() { return shellUiFontLfHeight() * 11 / 12; }
};
