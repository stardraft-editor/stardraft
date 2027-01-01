// Help (core/views_help.inc): Help > Documentation (the index), F1 (the page of what has the focus: in the Data
// workspace, the field under the mouse or the field clicked last; else the index), the side bar's Help and the Data
// form's help icons. With a tab open, the pages show in the Help workspace (gHelpWsView, in the main window); on the
// start page, in the help window (gHelpView). A new topic shows in the one that shows. Its links that go outside open in the browser; Send feedback about this
// page opens Report feedback with the page named. --dialog help[:<topic>] is its snapshot (sdlHelpShot).

HelpView gHelpView;    // the help window's
HelpView gHelpWsView;  // the Help workspace's (registerWorkspaceView)
bool gHelpOpen = false;
int gHelpOpened = 0;  // the times the window opened in this run (a snapshot's lines: after its windows closed)

void showFeedbackSdl(const std::wstring& on, draw::View* owner);  // (sdl_options.inc)

// The window's parts: the links, Send feedback (once).
void sdlHelpWire() {
    static bool wired = false;
    if (wired) return;
    wired = true;
    changelog::setHtmlHooks(!gSilent);  // (the HTML view's measuring canvas and its thread; the help pages have no images)
    for (HelpView* v : {&gHelpView, &gHelpWsView}) {
        v->onOpenUrl = [](const std::string& url) {
            if (gSilent) std::printf("help: the browser opens %s\n", url.c_str());  // (a test run opens no browser)
            else SDL_OpenURL(url.c_str());
        };
        v->onFeedback = [v](const std::wstring& name) {
            if (gSilent) return void(std::printf("help: Report feedback on \"%s\"\n", narrow(name).c_str()));  // (a test sends nothing)
            showFeedbackSdl(name, v);
        };
    }
    gHelpView.closed = [] { gHelpOpen = false; };
    gHelpWsView.setInWorkspace(true);
    gHelpFeedbackName = [] { return gHelpWsView.feedbackName(); };  // (Report feedback in the Help workspace: the page)
}

// The Help workspace shows: with no page yet (a way there other than Help's commands), its contents.
void sdlHelpWorkspaceShown() {
    sdlHelpWire();
    if (gHelpWsView.page().empty() && !stardraft::helpPages().empty()) gHelpWsView.show("");
}

// The help window at `topic` ("units-dat#hit-points"; "": the index). With no pages in this build: the page on the web.
void sdlShowHelp(const std::string& topic) {
    sdlHelpWire();
    if (stardraft::helpPages().empty()) {
        const stardraft::HelpTopic t = stardraft::helpSplitTopic(topic);
        gHelpView.onOpenUrl(stardraft::helpOnlineUrl(t.page.empty() ? "index" : t.page, t.anchor));
        return;
    }
    if (gRoot && gState.ed && gState.ed->isOpen() && !newPageCovers()) {  // a tab is open: the Help workspace
        if (gHelpOpen) gHelpView.close();
        gHelpWsView.show(topic);
        if (gWorkspace != Workspace::Help) ++gHelpOpened;
        setWorkspace(Workspace::Help);
        return;
    }
    gHelpView.show(topic);
    if (gHelpOpen || !gRoot || !gHost) return;
    gHelpOpen = true;
    ++gHelpOpened;
    const draw::Point sz = HelpView::size();
    const int h = std::min(sz.y, std::max(scale(360), gRoot->height() - scale(80)));
    gHost->openWindow(*gRoot, gHelpView, draw::WindowSpec{draw::WindowKind::Dialog, draw::Rect(0, 0, sz.x, h), L"Help"}, [] { gHelpOpen = false; });
}

// Q in the Help workspace: the quick picker with every section of every page (and each page's top), found by its
// heading, its page's title and its text (each typed word as it is written); a pick shows it.
std::vector<std::string> gHelpQuickTopics;  // the rows' topics, by the rows' values
void sdlHelpQuick() {
    gQuickCustom.cue = tr(L"Search help");
    gQuickCustom.exact = true;
    gQuickCustom.icon = UiIcon::Help;
    gQuickCustom.rows = [] {
        std::vector<PaletteUnit> out;
        gHelpQuickTopics.clear();
        auto row = [&](const std::string& topic, const std::wstring& label, const std::wstring& page, const std::string& text) {
            PaletteUnit u;
            u.value = int(gHelpQuickTopics.size()), u.label = label, u.section = page;
            u.hay = label + L" " + page + L" " + widen(text);
            std::transform(u.hay.begin(), u.hay.end(), u.hay.begin(), ::towlower);
            gHelpQuickTopics.push_back(topic);
            out.push_back(std::move(u));
        };
        for (const stardraft::HelpPage& p : stardraft::helpPages()) {
            const std::wstring page = widen(p.title);
            row(p.name, page, std::wstring(tr(L"Help page")), "");
            for (const stardraft::HelpSection& s : p.sections)
                if (!s.id.empty()) row(p.name + "#" + s.id, widen(s.title), page, s.text);
        }
        return out;
    };
    gQuickCustom.run = [](int v) {
        if (v >= 0 && v < int(gHelpQuickTopics.size())) sdlShowHelp(gHelpQuickTopics[size_t(v)]);
    };
    shellShowQuickPickerCustom();
}

// The help from the web (roadmap: the pages are on the web, searchable there): at the start, the pages kept from the
// last run (the cache folder's help-pages.json; help-pages-de.json for German), then the web's pages.json in the
// program's language on a thread; when they come, they are the
// pages (and kept for the next start). Without the network: the pages kept, else the ones built into the program.
void sdlHelpOnlineStart() {
    if (gSilent) return;  // (a test run: the built-in pages, no network)
    const fs::path cache = shellCacheFolder();
    const std::string lang = narrow(uiLanguageCode(gUiLang));
    stardraft::helpSetLanguage(lang);
    const fs::path kept = cache.empty() ? fs::path() : cache / (gUiLang == UiLang::English ? "help-pages.json" : "help-pages-" + lang + ".json");
    std::error_code ec;
    if (!kept.empty() && fs::exists(kept, ec)) {
        std::ifstream in(kept, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        stardraft::helpLoadPages(text);
    }
    std::thread([kept] {
        stardraft::platform::HttpRequest q;
        q.url = stardraft::helpWebFolder() + "pages.json";
        std::string text;
        const stardraft::platform::HttpReply r = stardraft::platform::httpRequest(q, &text);
        std::vector<stardraft::HelpPage> check;
        if (r.status != 200 || !r.complete || !stardraft::helpPagesFromJson(text, check)) return;  // (the pages stay)
        shellPost([text, kept] {
            if (!stardraft::helpLoadPages(text)) return;
            gHelpView.pagesChanged();
            gHelpWsView.pagesChanged();
            if (kept.empty()) return;
            std::error_code e;
            fs::create_directories(kept.parent_path(), e);
            std::ofstream out(kept, std::ios::binary | std::ios::trunc);
            out << text;
        });
    }).detach();
}

// F1: the topic of what has the focus. The Data workspace: the field under the mouse, else the field clicked last
// (its .dat's page when the field has no place on it); else the index.
std::string sdlHelpContextTopic() {
    if (gWorkspace == Workspace::Triggers)
        if (const std::string topic = trigVariableTopic(); !topic.empty()) return topic;
    if (gWorkspace == Workspace::Triggers)  // the selected block's problem: its part of Trigger checks (roadmap R38)
        if (TriggerNode* t = trigSelected())
            if (const TriggerCall* c = trigBlock(*t, gTP.sel))
                if (const auto issues = trigIssuesOf(c); !issues.empty()) return trigIssueTopic(issues.front()->message);
    if (gWorkspace == Workspace::Data && curTable()) {
        const std::string dat = curTable()->schema().name;
        const std::string field = gSdlDataForm.helpField();
        stardraft::HelpTopic t = field.empty() ? stardraft::HelpTopic{} : stardraft::helpFieldTopic(dat, field);
        if (t.empty() && stardraft::helpPage(dat + "-dat")) t = {dat + "-dat", ""};
        if (!t.empty()) return t.page + (t.anchor.empty() ? "" : "#" + t.anchor);
    }
    return "";
}

// The right-click menus' help item ("Help on <section>", sdlAddFeedbackItem): the help section of what was clicked,
// not of what has the focus. The views at `at` of `from`, the deepest first, as Report feedback names them
// (sdlFeedbackOn), and then their parents: for each, the editor's section whose heading is its name ("Minimap",
// "Brush (B): ..." is Brush), else the section of its kind of view (a terrain of the palette: the tool kind's section,
// Isometric or Rectangle; the Tiles list: Tile). On the map itself: the mode and its tool ("Ramp" with the Ramp tool).
// Else the workspace's section. "" when none. `title`: the section's heading. (from null: only `on`'s name.)
std::string sdlHelpTopicAt(draw::View* from, draw::Point at, const std::wstring& on, std::wstring& title) {
    const auto& pages = stardraft::helpPages();
    if (pages.empty()) return "";
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower((unsigned char)c));
        return s;
    };
    auto headingOf = [&](const std::string& topic) {
        const stardraft::HelpTopic t = stardraft::helpSplitTopic(topic);
        const stardraft::HelpPage* p = stardraft::helpPage(t.page);
        if (!p) return std::string();
        if (!t.anchor.empty())
            for (const stardraft::HelpSection& s : p->sections)
                if (s.id == t.anchor) return s.title;
        return p->title;
    };
    auto done = [&](const std::string& topic) {
        title = widen(headingOf(topic));
        return title.empty() ? std::string() : topic;
    };
    // The mode of the clicked panel (a palette panel or its tool strip shows its own mode, not always the map's), and
    // its state (its Isometric, Rectangle, Tile or Custom; null: the map's).
    Mode mode = gState.mode;
    const PanelState* panel = nullptr;
    if (from) {
        draw::Point local;
        for (draw::View* v = from->viewAt(at, local); v; v = v->parent()) {
            if (auto* pv = dynamic_cast<PalettePanelView*>(v)) { mode = pv->mode, panel = &pv->state(); break; }
            if (auto* ts = dynamic_cast<ToolStripView*>(v); ts && ts->state) { mode = ts->state->mode, panel = ts->state; break; }
            if (auto* fv = dynamic_cast<FloatPaletteView*>(v); fv && fv->toolsMode) { mode = *fv->toolsMode, panel = fv->toolsState; break; }
            if (auto* g = dynamic_cast<PaletteGridView*>(v)) { mode = g->mode; break; }
        }
        if (panel && panel == gActivePanel) panel = nullptr, mode = gState.mode;  // (the active panel's: AppState has it)
    }
    // a name as a heading of the editor's pages (the Map tools page's Terrain part only in Terrain mode: Units mode's
    // Spray is not Terrain's)
    const bool terrainMode = gWorkspace == Workspace::Map && mode == Mode::Terrain;
    std::vector<const char*> order;
    for (const char* p : {"map-objects", "map-view", "overlays", "map-settings", "map-data", "briefing", "assets", "map-checks", "files", "eud-projects",
                          "program-options", "symmetry-copies", "terrain-mirror", "learned-terrain", "area-measurement"})
        order.push_back(p);
    // then the other pages (the .dat pages only in the Data workspace: a field's name there; not the index: its
    // headings name groups of pages, not parts of the program)
    for (const auto& pg : pages) {
        if (pg.name == "index") continue;
        const bool dat = pg.name.size() > 4 && pg.name.compare(pg.name.size() - 4, 4, "-dat") == 0;
        if ((!dat || gWorkspace == Workspace::Data) && std::find_if(order.begin(), order.end(), [&](const char* o) { return pg.name == o; }) == order.end())
            order.push_back(pg.name.c_str());
    }
    // Names of the program's parts that are not a heading (a start of the name, as Report feedback gives it): their
    // section. Before the headings: the top bar's Overlays is the Display section, not the Overlays tab of the options.
    const bool project = activeProject() != nullptr;
    const std::string copyTopic = mode == Mode::Terrain ? "map-objects#copy-and-paste" : "map-objects#copy-paste-and-delete";
    const std::string dataTopic = activeGameMod() ? "files#mod" : project ? "eud-projects#data-workspace" : modTab() ? "map-data#cosmonarchy-data" : "map-data";
    const std::string brushTopic = mode == Mode::Terrain ? "map-objects#brush-shape-and-size" : "";
    auto byRule = [&](const std::string& name) -> std::string {
        const struct {
            const char* start;
            std::string topic;
            bool whole;  // the whole name, not its start
        } rules[] = {
            {"new project", "files#new", false},
            {"new map", "files#new", false},
            {"classic map card", "files#new", false},
            {"eud project card", "eud-projects#new-eud-project", false},
            {"a project or a map", "files#open", false},
            {"project or a map", "files#open", false},
            {"undo", "map-view#undo-and-redo", true},
            {"redo", "map-view#undo-and-redo", true},
            {"quick search", "map-view#quick-picker", false},
            {"overlays", "overlays", true},
            {"invite people", "files#collaborative-editing", false},
            {"join a collaborative", "files#collaborative-editing", false},
            {"report feedback", "program-options#help-menu", false},
            {"tell the developers", "program-options#help-menu", false},
            {"map workspace", "map-view#workspaces", false},
            {"data", dataTopic, true},
            {"map data page", "map-data", false},
            {"briefing workspace", "briefing", false},
            {"assets workspace", "assets", false},
            {"players page", "map-settings#players-and-forces", false},
            {"properties page", "map-settings#map-properties", false},
            {"help page", "program-options#the-help-window", false},
            {"help pages", "program-options#the-help-window", false},
            {"terrain panel", "map-objects#terrain", true},
            {"units panel", "map-objects#units", true},
            {"doodads panel", "map-objects#doodads", true},
            {"sprites panel", "map-objects#sprites", true},
            {"locations panel", "map-objects#locations", true},
            {"map layers panel", "map-objects#map-layers", true},
            {"terrain pie palette", "map-view#pie-palette", false},
            {"pie palette", "map-view#pie-palette", false},
            {"sort", "map-view#palettes", true},
            {"symmetry", "symmetry-copies", false},
            {"brush shape", brushTopic, false},
            {"show advanced values", mode == Mode::Terrain ? "map-objects#brush-tools" : "", false},
            {"hide advanced values", mode == Mode::Terrain ? "map-objects#brush-tools" : "", false},
            {"brush size", brushTopic, false},
            {"the height is the same", brushTopic, false},
            {"height is the same", brushTopic, false},
            {"brushes", "symmetry-copies", true},
            {"select units", "map-objects#select-and-move-units", true},
            {"place the unit", "map-objects#place-units", false},
            {"select a doodad", "map-objects#doodads", false},
            {"place the doodads", "map-objects#doodads", false},
            {"select a sprite", "map-objects#sprites", false},
            {"place the selected sprites", "map-objects#sprites", false},
            {"select, move and resize locations", "map-objects#edit-locations", false},
            {"form", "map-data#map-data-tabs", true},
            {"table", "map-data#map-data-table", true},
            {"all the files of the map", "assets#all-files", false},
            {"wav or ogg files", "assets#sounds", false},
            {"play", "assets#sounds", true},
            {"the map's tileset", "map-settings#tileset", false},
            {"map's tileset", "map-settings#tileset", false},
            {"change the size", "map-settings#resize-map", false},
            {"edit > resize map", "map-settings#resize-map", false},
            {"text as the game shows it", "map-settings#title-and-description", false},
            {"text with its codes", "map-settings#title-and-description", false},
        };
        for (const auto& r : rules)
            if (r.whole ? name == r.start : name.rfind(r.start, 0) == 0) return r.topic;
        if (gWorkspace == Workspace::Map)  // (the top bar's Cut, Copy, Paste and Delete: the mode's)
            for (const char* n : {"cut", "copy", "paste", "delete"})
                if (name == n) return copyTopic;
        return "";
    };
    auto byName = [&](const std::wstring& raw) -> std::string {
        std::wstring first = raw;  // (as Report feedback: the first line; not cut to 48 characters)
        if (const size_t n = first.find_first_of(L"\r\n\t"); n != std::wstring::npos) first.resize(n);
        std::erase(first, L'&');
        std::string name = lower(narrow(first));
        if (size_t c = name.find(": "); c != std::string::npos) name.resize(c);  // ("Brush (B): paint ...": its name)
        for (size_t a; (a = name.find('(')) != std::string::npos;) {  // (the key and the notes in parentheses)
            const size_t b = name.find(')', a);
            name.erase(a, b == std::string::npos ? std::string::npos : b - a + 1);
        }
        while (!name.empty() && (name.back() == ' ' || name.back() == '.' || name.back() == '\x85')) name.pop_back();
        while (!name.empty() && name.front() == ' ') name.erase(0, 1);
        for (const char* art : {"the ", "a "})
            if (name.rfind(art, 0) == 0) name = name.substr(std::strlen(art));
        if (name.empty()) return "";
        if (std::string t = byRule(name); !t.empty()) return t;
        std::vector<std::string> names{name};  // (and the name without a last word such as "panel": "Unit list panel")
        for (const std::string cut : {" panel", " card", " window", " tab", " tool", " pane", " button", " list"})
            if (name.size() > cut.size() + 2 && name.compare(name.size() - cut.size(), cut.size(), cut) == 0) names.push_back(name.substr(0, name.size() - cut.size()));
        // (pass 1 leaves out the Map tools page's Terrain part, from its Terrain heading to the next workspace, outside
        // Terrain mode; pass 2 takes it, last, as when Terrain was a page of its own)
        for (int pass = terrainMode ? 1 : 0; pass < 2; ++pass)
            for (const std::string& n : names)
                for (const char* page : order)
                    if (const stardraft::HelpPage* p = stardraft::helpPage(page)) {
                        bool terrainPart = false;
                        for (const stardraft::HelpSection& s : p->sections) {
                            if (s.level == 2 && s.depth == 2) terrainPart = std::strcmp(page, "map-objects") == 0 && s.id == "terrain";
                            if ((s.level == 2 || s.level == 3) && lower(s.englishTitle()) == n && (pass == 1 || !terrainPart))
                                return std::string(page) + "#" + s.id;
                        }
                    }
        for (const std::string& n : names)  // (a page's title: the mode bar's Terrain)
            for (const char* page : order)
                if (const stardraft::HelpPage* p = stardraft::helpPage(page); p && lower(p->englishTitle()) == n) return std::string(page);
        return "";
    };
    // the mode's own list (the palette): what its entries are for
    auto paletteTopic = [&]() -> std::string {
        switch (mode) {
        case Mode::Terrain: {
            static const char* const kinds[] = {"map-objects#isometric", "map-objects#tile", "map-objects#custom-terrain", "map-objects#rectangle"};
            const int k = !panel ? terrainKind() : !panel->terrainRect ? 0 : panel->tiles && panel->tiles->solid ? 3 : panel->tiles && panel->tiles->stamps ? 2 : 1;
            return k >= 0 && k < 4 ? kinds[k] : "map-objects#terrain";
        }
        case Mode::Units: return "map-objects#place-units";
        case Mode::Doodads: return "map-objects#doodads";
        case Mode::Sprites: return "map-objects#sprites";
        case Mode::Locations: return "map-objects#locations";
        case Mode::Layers: return "map-objects#map-layers";
        case Mode::Notes: return "map-objects#notes";
        case Mode::Elements: return "map-objects#elements";
        }
        return "";
    };
    // a number box of the tool strip (kNumSize...: views_toolstrip.inc)
    auto numberTopic = [&](int which) -> std::string {
        switch (which) {
        case kNumSize:
        case kNumHeight:
        case kNumShape: return brushTopic.empty() ? paletteTopic() : brushTopic;
        case kNumDensity: return mode == Mode::Terrain ? "map-objects#spray" : paletteTopic();
        case kNumTurns: return "symmetry-copies";
        case kNumMix: return "map-objects#fill";
        case kNumDetail: return "remix-brush";
        }
        return "";
    };
    // a kind of view of the editor: its section
    auto byKind = [&](draw::View* v) -> std::string {
        auto is = [v](auto* type) { return dynamic_cast<std::remove_pointer_t<decltype(type)>*>(v) != nullptr; };
        if (is((PaletteGridView*)nullptr) || is((PalettePanelView*)nullptr) || is((FloatPaletteView*)nullptr) || is((ToolStripView*)nullptr))
            return paletteTopic();  // (the tool strip: a button that is not a heading, Units mode's Spray: the mode's)
        if (is((TilesGridView*)nullptr) || is((TilesPanelView*)nullptr))
            return gTiles && gTiles->stamps ? "map-objects#custom-terrain" : gTiles && gTiles->solid ? "map-objects#rectangle" : "map-objects#tile";
        if (is((StampsListView*)nullptr)) return "map-objects#custom-terrain";
        if (is((VariationsView*)nullptr)) return "map-objects#tile-variations";
        if (is((LayersPanelView*)nullptr)) return "map-objects#map-layers";
        if (is((MirrorToggles*)nullptr) || is((MirrorPopoutView*)nullptr) || is((SymmetryOptionsPanel*)nullptr) || is((SymmetryTerrainGrid*)nullptr))
            return "symmetry-copies";
        // A map page's frame (its title and its tabs: Classic triggers | Dynamic triggers, Units | Upgrades...): the
        // page's section, not the window's tabs of the open maps (files#tabs). The Triggers page: its shown tab's page.
        if (is((MapPagesView*)nullptr)) return gWorkspace == Workspace::ClassicTriggers ? (sdldyn::gTab == 1 ? "dynamic-triggers" : "classic-triggers") : "";
        if (is((QuickPickView*)nullptr)) return "map-view#quick-picker";
        if (is((PickPieView*)nullptr) || is((PieView*)nullptr)) return "map-view#pie-palette";
        if (is((UnitPropsView*)nullptr)) return "map-objects#unit-properties";
        if (is((LocationPropsView*)nullptr)) return "map-objects#edit-locations";
        if (is((LocationListPanel*)nullptr)) return "map-objects#locations";
        if (is((MinimapView*)nullptr)) return "map-view#minimap";
        if (is((LogPaneView*)nullptr)) return "map-view#log";
        if (is((OverlaysPanel*)nullptr)) return "overlays#display-options";
        if (is((AreaMeasureBar*)nullptr)) return "area-measurement";
        if (is((SimMiningPanelView*)nullptr) || is((SimRushPanelView*)nullptr)) return "map-checks#simulation";
        if (is((FilesPage*)nullptr)) return "assets";
        if (auto* ov = dynamic_cast<OptionsView*>(v)) {  // (its open tab's section: General, Appearance...)
            if (const int t = ov->tab(); t >= 0 && t < optionsview::kTabCount)
                if (const stardraft::HelpPage* p = stardraft::helpPage("program-options"))
                    for (const stardraft::HelpSection& s : p->sections)
                        if (s.level == 3 && lower(s.englishTitle()) == lower(narrow(optionsview::kTabs[t].name))) return "program-options#" + s.id;
            return "program-options#program-options";
        }
        if (is((ShortcutsView*)nullptr)) return "keyboard-shortcuts";
        if (is((MapStringsView*)nullptr)) return "map-settings#strings";
        if (is((BriefingPageView*)nullptr)) return "briefing";
        if (is((MapPropsView*)nullptr)) return "map-settings#map-properties";
        return "";
    };
    bool onMap = false;
    if (from) {
        onMap = gRoot && from == &gRoot->map;
        draw::Point local;
        draw::View* deep = from->viewAt(at, local);
        for (draw::View* v = deep ? deep : from; v; v = v->parent()) {
            if (gRoot && v == &gRoot->map) break;  // (the map: its mode and tool, below)
            const draw::Point o = v->origin(), f = from->origin();
            if (auto* ts = dynamic_cast<ToolStripView*>(v))  // (a number box: its value's section, its step buttons too)
                if (const int which = ts->numberAt({at.x + f.x - o.x, at.y + f.y - o.y}); which >= 0)
                    if (std::string t = numberTopic(which); !t.empty()) return done(t);
            if (std::string t = byName(v->feedbackName({at.x + f.x - o.x, at.y + f.y - o.y})); !t.empty()) return done(t);
            if (std::string t = byKind(v); !t.empty()) return done(t);
        }
    }
    // Then the name that Report feedback gives (some menus open from another view than the one that was clicked: the
    // side bar's panel tabs), unless it is only the workspace's or the map's name.
    if (!on.empty() && on != feedbackWorkspaceName(gWorkspace) && on != L"the map")
        if (std::string t = byName(on); !t.empty()) return done(t);
    // the workspace, and on the map its right-click menu
    switch (gWorkspace) {
    case Workspace::Map:
        if (!gState.ed || !gState.ed->isOpen()) return done("getting-started");
        if (!onMap) return done("map-view");
        // the map itself: its right-click menu, the mode's (the menu that this is)
        switch (gState.mode) {
        case Mode::Terrain: return done("map-objects#terrain-right-click-menu");
        case Mode::Locations: return done("map-objects#location-menu");
        case Mode::Layers: return done("map-objects#map-layers");
        case Mode::Notes: return done("map-objects#notes");
        case Mode::Elements: return done("map-objects#elements");
        default: return done("map-objects#right-click-menu");
        }
    case Workspace::Data: return done(activeGameMod() ? "files#mod" : project ? "eud-projects#data-workspace" : modTab() ? "map-data#cosmonarchy-data" : "map-data");
    case Workspace::ClassicSettings: return done("map-data");
    case Workspace::Triggers:
        if (const std::string topic = project ? trigVariableTopic() : ""; !topic.empty()) return done(topic);
        return done(project ? "eud-triggers" : "classic-triggers");
    case Workspace::ClassicTriggers: return done(sdldyn::gTab == 1 ? "dynamic-triggers" : "classic-triggers");
    case Workspace::Briefing: return done(activeGameMod() ? "files#mod-campaign" : "briefing");
    case Workspace::Assets:
    case Workspace::Files: return done(activeGameMod() ? "files#mod" : "assets");
    case Workspace::Project: return done(activeGameMod() ? "files#mod" : "eud-projects#the-project-page");
    case Workspace::AiScripts: return done("ai-scripts");
    case Workspace::Elements: return done("eud-triggers#elements");
    case Workspace::Screens: return done("files#mod-screens");
    case Workspace::Properties: return done("map-settings#map-properties");
    case Workspace::Players: return done("map-settings#players-and-forces");
    case Workspace::Help: return done("program-options#the-help-window");
    }
    return "";
}

bool sdlHelpRuns(int id) { return id == ID_HELP_DOCS || id == ID_HELP_CONTEXT || id == ID_HELP_CREDITS; }
bool sdlHelpCommand(int id) {
    if (id == ID_HELP_DOCS) return sdlShowHelp(""), true;
    if (id == ID_HELP_CONTEXT) return sdlShowHelp(sdlHelpContextTopic()), true;
    if (id == ID_HELP_CREDITS) return sdlShowHelp("credits"), true;
    return false;
}

// --- Snapshots and checks ---------------------------------------------------------------------------------------------

// --dialog help[:<topic>]: the help window at the topic (the index when none), at its own size. --dialog
// help:search:<words>: the search's list.
draw::View* sdlHelpShot(const std::string& arg, int& w, int& h) {
    if (arg != "help" && arg.rfind("help:", 0) != 0) return nullptr;
    sdlHelpWire();
    const draw::Point sz = HelpView::size();
    w = sz.x, h = sz.y;
    gHelpView.setFrame({0, 0, w, h});
    const std::string rest = arg.size() > 5 ? arg.substr(5) : "";
    if (rest.rfind("search:", 0) == 0) gHelpView.show(""), gHelpView.setSearch(widen(rest.substr(7)));
    else gHelpView.show(rest);
    return &gHelpView;
}

// After the picture (and after the inputs): what the help window shows (the Help workspace's view while it shows; "the
// window opened" counts both). Its page, the place, the scroll, the list's
// rows, the buttons, and each link of the page that goes to another help page.
void sdlHelpShotLines(bool any) {
    if (!any && !gHelpOpened) return;
    HelpView& v = gWorkspace == Workspace::Help ? gHelpWsView : gHelpView;
    std::printf("help: the window opened %d times, page %s, place \"%s\", title \"%s\"\n", gHelpOpened, v.page().c_str(), v.anchor().c_str(),
                v.title().c_str());
    if (!v.anchor().empty())
        std::printf("help: the place is at %d px, the page scrolled to %d px (of %d)\n", v.html().anchorY(v.anchor()), v.scroller().offsetY(),
                    v.scroller().maxOffsetY());
    std::printf("help: laid out %d x %d px, online %s\n", v.html().width(), v.html().contentHeight(), v.onlineUrl().c_str());
    std::printf("help: list of %d rows (%s), selected %d\n", v.rows(), v.searching() ? "search" : "pages", v.selectedRow());
    for (int i = 0; i < v.rows() && i < 400; ++i) std::printf("help: row %d \"%s\" %s\n", i, narrow(v.rowTitle(i)).c_str(), v.rowTopic(i).c_str());
    std::string buttons;
    for (const std::wstring& b : v.buttons()) buttons += (buttons.empty() ? "" : ", ") + narrow(b);
    std::printf("help: buttons %s; feedback names \"%s\"\n", buttons.c_str(), narrow(v.feedbackName()).c_str());
    int pageLinks = 0, outside = 0;
    for (const stardraft::html::Link& l : v.html().links()) (stardraft::helpLinkTarget(l.url).topic.empty() ? outside : pageLinks)++;
    std::printf("help: %d links to help pages, %d to other places\n", pageLinks, outside);
}

// --check helplinks: a click on the first link to another help page opens it in the window, Back goes back to the
// page before, a click on a row of the list opens its page, and Send feedback about this page names the page.
bool sdlHelpCheck(const std::string& what, std::string& out) {
    if (what != "helplinks") return false;
    out.clear();
    HelpView& v = gHelpView;
    sdlHelpWire();
    if (stardraft::helpPages().empty()) return out = "helplinks: no help pages in this build (WRONG)\n", true;
    v.setFrame({0, 0, HelpView::size().x, HelpView::size().y});
    v.show("units-dat");
    v.html().layout(v.scroller().viewportWidth());
    std::string target;
    const std::vector<stardraft::html::Link> links = v.html().links();
    for (const stardraft::html::Link& l : links)
        if (const stardraft::HelpLink t = stardraft::helpLinkTarget(l.url); !t.topic.empty() && t.topic.page != "units-dat") {
            target = t.topic.page;
            draw::MouseEvent e;
            e.pt = {(l.box.left + l.box.right) / 2, (l.box.top + l.box.bottom) / 2};
            for (const draw::MouseKind k : {draw::MouseKind::Move, draw::MouseKind::Down, draw::MouseKind::Up}) e.kind = k, v.html().mouse(e);
            break;
        }
    out += "helplinks: a click on the link to " + target + " shows " + v.page() + (v.page() == target && !target.empty() ? " (yes)" : " (WRONG)") + "\n";
    const bool back = v.back();
    out += std::string("helplinks: Back shows ") + v.page() + (back && v.page() == "units-dat" ? " (yes)" : " (WRONG)") + "\n";
    v.setSearch(L"");
    int row = -1;
    for (int i = 0; i < v.rows(); ++i)
        if (v.rowTopic(i) == "weapons-dat") row = i;
    // (the side bar scrolled so that the row shows 200 px from its top, as a row that a click reaches: it must stay there)
    if (row >= 0) v.setListScroll(v.listScroll() + v.rowY(row) - 200);
    const int rowBefore = row >= 0 ? v.rowY(row) : 0;
    v.clickRow(row);
    int rowAfter = -1;
    for (int i = 0; i < v.rows(); ++i)
        if (v.rowTopic(i) == "weapons-dat") rowAfter = v.rowY(i);
    out += "helplinks: a click on the row of weapons-dat shows " + v.page() + ", its row at " + std::to_string(rowBefore) + " then " +
           std::to_string(rowAfter) + " px" + (v.page() == "weapons-dat" && rowAfter == rowBefore ? " (yes)" : " (WRONG)") + "\n";
    v.setSearch(L"cooldown");
    const std::string first = v.rows() > 0 ? v.rowTopic(0) : "";
    v.clickRow(0);
    out += "helplinks: the search \"cooldown\" has " + std::to_string(v.rows()) + " rows; the first, " + first + ", shows " + v.page() + "#" + v.anchor() +
           (first == "weapons-dat#weapon-cooldown" && v.anchor() == "weapon-cooldown" ? " (yes)" : " (WRONG)") + "\n";
    out += "helplinks: the feedback names \"" + narrow(v.feedbackName()) + "\"" + (v.feedbackName() == L"Help page: Weapons (weapons.dat)" ? " (yes)" : " (WRONG)") + "\n";
    // The side bar's tree: on units-dat (at its top) the groups are closed; the arrow of Fields shows its topics (not
    // their fields), the arrow of a topic its fields, and the arrow of Fields again hides them all.
    v.setSearch(L"");
    v.show("units-dat");
    auto under = [&] {
        int n = 0, deepest = 0;
        for (int i = 0; i < v.rows(); ++i)
            if (v.rowTopic(i).rfind("units-dat#", 0) == 0) ++n, deepest = std::max(deepest, v.rowDepth(i));
        return std::pair<int, int>{n, deepest};
    };
    const auto closed = under();
    const bool f = v.toggleHeading("fields");
    const auto fields = under();
    const bool t = v.toggleHeading("health-and-armor");
    const auto topic = under();
    v.toggleHeading("fields");
    const auto again = under();
    const bool ok = closed.second == 2 && f && fields.first > closed.first && fields.second == 3 && t && topic.second == 4 &&
                    topic.first > fields.first && again == closed;
    out += "helplinks: the side bar of units-dat has " + std::to_string(closed.first) + " rows closed, " + std::to_string(fields.first) +
           " with Fields open, " + std::to_string(topic.first) + " with Health and armor open, " + std::to_string(again.first) +
           " with Fields closed again" + (ok ? " (yes)" : " (WRONG)") + "\n";
    return true;
}
