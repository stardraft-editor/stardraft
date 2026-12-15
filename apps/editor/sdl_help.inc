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
// last run (the cache folder's help-pages.json), then the web's pages.json on a thread; when they come, they are the
// pages (and kept for the next start). Without the network: the pages kept, else the ones built into the program.
void sdlHelpOnlineStart() {
    if (gSilent) return;  // (a test run: the built-in pages, no network)
    const fs::path cache = shellCacheFolder();
    const fs::path kept = cache.empty() ? fs::path() : cache / "help-pages.json";
    std::error_code ec;
    if (!kept.empty() && fs::exists(kept, ec)) {
        std::ifstream in(kept, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        stardraft::helpLoadPages(text);
    }
    std::thread([kept] {
        stardraft::platform::HttpRequest q;
        q.url = std::string(stardraft::kHelpOnline) + "pages.json";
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

// The right-click menus' help item ("Help on <section>", sdlAddFeedbackItem): the help section of what was clicked.
// First the field of the Data form (as F1); then a section of the editor's pages whose heading is the name that the
// menu's Report feedback gives (`on`: "Minimap", "Unit list"); else the section of the workspace, and in the Map
// workspace of the mode and its tool ("Ramp" with the Ramp tool). "" when none. `title`: the section's heading.
std::string sdlHelpTopicOn(const std::wstring& on, std::wstring& title) {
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
    if (gWorkspace == Workspace::Data && curTable())
        if (std::string t = sdlHelpContextTopic(); !t.empty() && t.find('#') != std::string::npos) return done(t);
    // the clicked thing's name, as a heading of the editor's pages
    static const char* const kEditorPages[] = {"map-view", "terrain", "map-objects", "map-settings", "map-checks", "files",
                                               "eud-projects", "program-options", "symmetry-copies", "terrain-mirror",
                                               "learned-terrain", "area-measurement"};
    std::string name = lower(narrow(on));
    if (name.rfind("the ", 0) == 0) name = name.substr(4);
    std::vector<std::string> names{name};  // (and the name without a last word such as "list": "Unit list" is a heading)
    for (const std::string cut : {" panel", " card", " window", " tab", " tool", " pane"})
        if (name.size() > cut.size() + 2 && name.compare(name.size() - cut.size(), cut.size(), cut) == 0) names.push_back(name.substr(0, name.size() - cut.size()));
    for (const std::string& n : names)
        for (const char* page : kEditorPages)
            if (const stardraft::HelpPage* p = n.empty() ? nullptr : stardraft::helpPage(page))
                for (const stardraft::HelpSection& s : p->sections)
                    if ((s.level == 2 || s.level == 3) && lower(s.title) == n) return done(std::string(page) + "#" + s.id);
    // the workspace, the mode and the tool
    const bool project = activeProject() != nullptr;
    switch (gWorkspace) {
    case Workspace::Map:
        if (!gState.ed || !gState.ed->isOpen()) return done("getting-started");
        switch (gState.mode) {
        case Mode::Terrain: {
            const int t = currentTool();
            if (t == TBrush) return done("terrain#brush");
            if (t == TSpray) return done("terrain#spray");
            if (t == TFill || t == TReplace) return done("terrain#fill");
            if (t == TJumble) return done("terrain#jumble");
            if (t == TErase) return done("terrain#erase");
            if (t == TSelect || t == TWand || t == TLasso) return done("terrain#select-lasso-and-magic-wand");
            if (t == TMoveSel) return done("terrain#move");
            if (t == TBridge) return done("terrain#bridge");
            if (t == TRamp) return done("terrain#ramp");
            if (t == TFog || t == TFogErase) return done("terrain#fog-of-war-tools");
            if (t == TRemix) return done("remix-brush");
            if (t == TMeasure || t == TMeasureRect || t == TMeasurePoly || t == TMeasureLine) return done("area-measurement");
            if (t >= TLine && t <= TDiamondFill) return done("terrain#shape-tools");
            return done("terrain");
        }
        case Mode::Units: return done("map-objects#units");
        case Mode::Doodads: return done("map-objects#doodads");
        case Mode::Sprites: return done("map-objects#sprites");
        case Mode::Locations: return done("map-objects#locations");
        case Mode::Layers: return done("map-objects#map-layers");
        }
        return "";
    case Workspace::Data: return done(project ? "eud-projects#data-workspace" : "map-settings#map-data");
    case Workspace::ClassicSettings: return done("map-settings#map-data");
    case Workspace::Triggers: return done(project ? "eud-triggers" : "classic-triggers");
    case Workspace::ClassicTriggers: return done("classic-triggers");
    case Workspace::Briefing: return done("map-settings#briefing");
    case Workspace::Assets:
    case Workspace::Files: return done("files#assets");
    case Workspace::Project: return done("eud-projects#the-project-page");
    case Workspace::AiScripts: return done("ai-scripts");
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
