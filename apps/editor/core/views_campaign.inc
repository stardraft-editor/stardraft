// The Campaign window (roadmap R25; portable, core.inc): File > Campaign > New campaign, Open campaign and Show the
// campaign. A campaign is a folder with campaign.json (stardraft/campaign.h): its maps in their order. The window lists
// them; the buttons add the open map or a map file, move a map up or down, take it out of the list (the file stays),
// open it in a tab, and copy its data (unit, upgrade and technology settings) or its terrain into the open map (one
// undo step in the open map). Under the maps: the decisions (docs/dev/campaign-outcomes.md), and the build of the
// campaign into its output folder (stardraft/campaign_build.h). The target (Remastered or Classic) is at the top; the
// list at the bottom shows the results of the checks (Check the campaign, or the last build).

stardraft::Campaign gCampaign;
bool gCampaignOpen = false;  // a campaign is open (gCampaign holds it)

// The open map's place in the open campaign (-1: not in it) and the decisions set in it. Found again only when the map's
// path or the campaign's maps and decisions change (the trigger rows ask at each paint; the file system is slow).
struct CampaignHere {
    int map = -1;
    std::vector<int> sets;
};
const CampaignHere& campaignHere() {
    static CampaignHere here;
    static std::wstring key;
    const AppState& app = shellState();
    std::wstring k;
    if (gCampaignOpen && app.ed && !app.ed->path().empty()) {
        k = app.ed->path().wstring() + L"|" + gCampaign.folder.wstring();
        for (const auto& m : gCampaign.maps) k += L"|" + m.wstring();
        for (const auto& d : gCampaign.decisions) k += L"|" + widen(d.name) + L">" + d.map.wstring();
    }
    if (k != key) {
        key = k, here = {};
        if (!k.empty() && (here.map = gCampaign.mapIndex(app.ed->path())) >= 0) here.sets = gCampaign.decisionsSetIn(here.map);
    }
    return here;
}

void shellShowCampaignWindow();  // (the host: the window, once)
std::wstring shellPickFolder(const std::wstring& title);
void openAny(const std::filesystem::path& path);

// Is map i outside the source folder (its list row shows its folder)?
bool campaignOutside(size_t i) {
    std::error_code ec;
    return std::filesystem::weakly_canonical(gCampaign.mapFile(i).parent_path(), ec) != std::filesystem::weakly_canonical(gCampaign.sourceFolder(), ec);
}
// A counter's unit: its name (the open map's names), else its number.
std::wstring campaignUnitName(int unit) {
    const AppState& app = shellState();
    const std::wstring n = app.ed && app.ed->isOpen() ? unitDisplayName(unit) : std::wstring();
    return n.empty() ? (unit == 181 ? L"Cantina" : L"Unit " + std::to_wstring(unit)) : n;
}

class CampaignView final : public draw::View {
public:
    CampaignView()
        : addOpen_(L"Add the open map", stardraft::kit::Tone::Normal, [this] { addOpenMap(); }),
          addFile_(L"Add a map\x2026", stardraft::kit::Tone::Normal, [this] { addMapFile(); }),
          up_(L"Move up", stardraft::kit::Tone::Normal, [this] { move(-1); }),
          down_(L"Move down", stardraft::kit::Tone::Normal, [this] { move(1); }),
          remove_(L"Take out", stardraft::kit::Tone::Normal, [this] { takeOut(); }),
          open_(L"Open", stardraft::kit::Tone::Primary, [this] { openSelected(); }),
          copyData_(L"Copy its data into the open map", stardraft::kit::Tone::Normal, [this] { copyInto(false); }),
          copyTerrain_(L"Copy its terrain into the open map", stardraft::kit::Tone::Normal, [this] { copyInto(true); }),
          addDecision_(L"Add a decision\x2026", stardraft::kit::Tone::Normal, [this] { addDecision(); }),
          removeDecision_(L"Remove the decision", stardraft::kit::Tone::Normal, [this] { removeDecision(); }),
          output_(L"Change the output folder\x2026", stardraft::kit::Tone::Normal, [this] { changeOutput(); }),
          check_(L"Check the campaign", stardraft::kit::Tone::Normal, [this] { checkAll(); }),
          build_(L"Build the campaign", stardraft::kit::Tone::Primary, [this] { buildAll(); }) {
        title_.setFont(kitpaint::titleFontDesc());
        note_.setTone(stardraft::kit::LabelTone::Dim);
        note_.setWrap(true);
        targetLabel_.setText(L"Target");
        target_.setItems({{tr(L"StarCraft: Remastered"), -1, -1}, {tr(L"Classic: 1.16.1 and Remastered"), -1, -1}});
        target_.wheelSteps = false;  // (a change of the target clears the checks: only the list or the keys change it)
        target_.onChange = [this](int i) { setTarget(i == 1 ? stardraft::CampaignTarget::Classic : stardraft::CampaignTarget::Remastered); };
        checksTitle_.setText(L"Checks");
        checks_.label = [this](int i) {
            const auto& [stops, text] = results_[size_t(i)];
            return (stops ? tr(L"Stops the build: ") : tr(L"Warning: ")) + text;
        };
        checks_.setEmptyHint(L"Not checked yet");
        list_.label = [](int i) {
            return std::to_wstring(i + 1) + L". " + gCampaign.maps[size_t(i)].filename().wstring() +
                   (campaignOutside(size_t(i)) ? L"   (" + gCampaign.mapFile(size_t(i)).parent_path().wstring() + L")" : L"");
        };
        list_.onActivate = [this](int) { openSelected(); };
        list_.onSelect = [this] { enable(); };
        list_.setEmptyHint(L"No maps yet: add the open map, or a map file");
        decisions_.label = [](int i) {
            const stardraft::CampaignDecision& d = gCampaign.decisions[size_t(i)];
            std::wstring outcomes;
            for (size_t k = 0; k < d.outcomes.size(); ++k)
                outcomes += (k ? L", " : L"") + std::wstring(1, wchar_t(stardraft::campaignOutcomeLetter(int(k)))) + L" " + widen(d.outcomes[k]);
            return widen(d.name) + L"   (" + d.map.stem().wstring() + L")   " + outcomes + L"   [" + campaignUnitName(d.unit) + L", Player " +
                   std::to_wstring(d.player + 1) + L"]";
        };
        decisions_.onSelect = [this] { enable(); };
        decisions_.setEmptyHint(L"No decisions: select the map that sets one, then Add a decision");
        decisionsTitle_.setText(L"Decisions");
        add(title_, {0, 0, 0, 0});
        add(note_, {0, 0, 0, 0});
        add(list_, {0, 0, 0, 0});
        add(decisionsTitle_, {0, 0, 0, 0});
        add(decisions_, {0, 0, 0, 0});
        add(targetLabel_, {0, 0, 0, 0});
        add(target_, {0, 0, 0, 0});
        add(checksTitle_, {0, 0, 0, 0});
        add(checks_, {0, 0, 0, 0});
        for (stardraft::kit::Button* b : buttons()) add(*b, {0, 0, 0, 0});
    }
    static draw::Point size() { return {scale(820), scale(760)}; }

    // The campaign again (another one opened, or its list changed).
    void refresh() {
        title_.setText(gCampaign.name.empty() ? std::wstring(L"Campaign") : widen(gCampaign.name));
        note_.setText(L"Source maps in \"" + gCampaign.source.wstring() + L"\", output maps in \"" + gCampaign.output.wstring() + L"\"");
        target_.setValue(gCampaign.target == stardraft::CampaignTarget::Classic ? 1 : 0);
        list_.setCount(int(gCampaign.maps.size()));
        decisions_.setCount(int(gCampaign.decisions.size()));
        if (gCampaign.folder != resultsOf_) clearResults();  // (another campaign: its checks are not run yet)
        enable();
        invalidate();
    }
    // Check the campaign: the checks of the build, no file written (also for a snapshot).
    void checkAll() {
        AppState& app = shellState();
        stardraft::CampaignBuildReport report;
        std::string err;
        setMessage(L"Checking the campaign\x2026");
        const bool ok = stardraft::checkCampaign(app.data, gCampaign, report, err);
        showResults(report, ok ? std::string() : err);
        setMessage(results_.empty() ? std::wstring(L"The checks found no problems") : std::to_wstring(results_.size()) + (results_.size() == 1 ? L" result of the checks" : L" results of the checks"));
    }
    // The results of the checks as text (a snapshot prints them).
    std::vector<std::pair<bool, std::wstring>> results() const { return results_; }

    void resized() override {
        const int pad = scale(16), bw = scale(250), bh = scale(stardraft::kit::kButtonH), gap = scale(8);
        const int right = width() - pad - bw - gap * 2;
        title_.setFrame({pad, pad, width() - pad, pad + scale(30)});
        note_.setFrame({pad, pad + scale(32), width() - pad, pad + scale(52)});
        targetLabel_.setFrame({pad, pad + scale(58), pad + scale(70), pad + scale(58) + bh});
        target_.setFrame({pad + scale(74), pad + scale(58), pad + scale(74) + scale(300), pad + scale(58) + bh});
        const int top = pad + scale(66) + bh, rest = height() - top - pad;
        const int split = top + rest * 9 / 20, split2 = top + rest * 14 / 20;
        list_.setFrame({pad, top, right, split});
        decisionsTitle_.setFrame({pad, split + gap, right, split + gap + scale(22)});
        decisions_.setFrame({pad, split + gap + scale(24), right, split2});
        checksTitle_.setFrame({pad, split2 + gap, right, split2 + gap + scale(22)});
        checks_.setFrame({pad, split2 + gap + scale(24), right, height() - pad});
        int y = top;
        for (stardraft::kit::Button* b : buttons()) {
            if (b == &addDecision_) y = std::max(y, split + gap + scale(24));
            b->setFrame({width() - pad - bw, y, width() - pad, y + bh});
            y += bh + gap + (b == &addFile_ || b == &open_ || b == &removeDecision_ ? scale(10) : 0);
        }
    }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kBg); }
    // The buttons follow the main window's open map too (the frame hook asks each frame; only a change repaints).
    void enable() {
        const int i = selected();
        const AppState& app = shellState();
        const bool mapOpen = app.ed && app.ed->isOpen();
        auto set = [](stardraft::kit::Button& b, bool on) {
            if (b.enabled() != on) b.setEnabled(on);
        };
        set(addOpen_, mapOpen && !app.ed->path().empty());
        set(up_, i > 0), set(down_, i >= 0 && i + 1 < int(gCampaign.maps.size()));
        set(remove_, i >= 0), set(open_, i >= 0);
        set(copyData_, i >= 0 && mapOpen), set(copyTerrain_, i >= 0 && mapOpen);
        set(addDecision_, i >= 0), set(removeDecision_, selectedDecision() >= 0), set(check_, !gCampaign.maps.empty()),
            set(build_, !gCampaign.maps.empty());
    }

private:
    std::vector<stardraft::kit::Button*> buttons() {
        return {&addOpen_, &addFile_, &up_, &down_, &remove_, &open_, &copyData_, &copyTerrain_, &addDecision_, &removeDecision_, &output_, &check_, &build_};
    }
    void clearResults() {
        results_.clear(), resultsOf_ = gCampaign.folder;
        checks_.setEmptyHint(L"Not checked yet");
        checks_.setCount(0);
    }
    // The checks' results in the list: the problems that stop the build first, then the warnings. `failed`: the cause
    // when the checks could not run (a map that does not open, too many copies).
    void showResults(const stardraft::CampaignBuildReport& report, const std::string& failed) {
        results_.clear(), resultsOf_ = gCampaign.folder;
        if (!failed.empty()) results_.push_back({true, widen(failed)});
        for (const std::string& e : report.errors) results_.push_back({true, widen(e)});
        for (const std::string& w : report.warnings) results_.push_back({false, widen(w)});
        checks_.setEmptyHint(L"The checks found no problems");
        checks_.setCount(int(results_.size()));
        invalidate();
    }
    void setTarget(stardraft::CampaignTarget t) {
        if (gCampaign.target == t) return;
        gCampaign.target = t;
        clearResults();  // (the checks of the other target)
        saved();
    }
    int selectedDecision() const {
        const int i = decisions_.cursor();
        return i >= 0 && i < int(gCampaign.decisions.size()) ? i : -1;
    }
    // A decision of the selected map: its name, then its outcomes (2 to 8, separated by commas).
    void addDecision() {
        const int i = selected();
        if (i < 0) return;
        std::wstring name, outcomes;
        if (!shellPromptText(L"Decision name", name) || name.empty()) return;
        if (!shellPromptText(L"Outcomes (separated by commas)", outcomes)) return;
        std::vector<std::string> list;
        std::string part;
        for (char ch : narrow(outcomes) + ",") {
            if (ch != ',') {
                part.push_back(ch);
                continue;
            }
            while (!part.empty() && part.front() == ' ') part.erase(part.begin());
            while (!part.empty() && part.back() == ' ') part.pop_back();
            if (!part.empty()) list.push_back(part);
            part.clear();
        }
        std::string err;
        if (!gCampaign.addDecision(narrow(name), gCampaign.maps[size_t(i)], list, err)) return shellErrorBox(widen(err), L"Add a decision");
        saved();
        decisions_.selectOnly(int(gCampaign.decisions.size()) - 1);
    }
    void removeDecision() {
        const int i = selectedDecision();
        if (i < 0) return;
        gCampaign.decisions.erase(gCampaign.decisions.begin() + i);
        saved();
    }
    void changeOutput() {
        const std::wstring dir = shellPickFolder(L"Select the output folder");
        if (dir.empty()) return;
        std::error_code ec;
        const std::filesystem::path rel = std::filesystem::relative(dir, gCampaign.folder, ec);
        gCampaign.output = !ec && !rel.empty() && rel.native()[0] != L'.' ? rel : std::filesystem::path(dir);
        saved();
    }
    // The source maps into the output folder: one map for each outcome that a map reads.
    void buildAll() {
        AppState& app = shellState();
        stardraft::CampaignBuildReport report;
        std::string err;
        if (app.ed && app.ed->modified() && gCampaign.mapIndex(app.ed->path()) >= 0)
            return shellErrorBox(L"Could not build the campaign. The open map has changes that are not saved. Save it, then build again.",
                                 L"Build the campaign");
        setMessage(L"Building the campaign\x2026");
        const bool ok = stardraft::buildCampaign(app.data, gCampaign, report, err);
        // (a check that stops the build: its results are in the list; else the cause in a box)
        showResults(report, ok || !report.errors.empty() ? std::string() : err);
        if (!ok) {
            setMessage(L"Could not build the campaign. " + widen(err));
            if (report.errors.empty()) shellErrorBox(L"Could not build the campaign. " + widen(err) + L".", L"Build the campaign");
            return;
        }
        setMessage(L"Built " + std::to_wstring(report.written.size()) + (report.written.size() == 1 ? L" map" : L" maps") + L" of the campaign");
    }
    int selected() const {
        const int i = list_.cursor();
        return i >= 0 && i < int(gCampaign.maps.size()) ? i : -1;
    }
    void saved() {
        clearResults();  // (a changed campaign: the checks are not run for it)
        std::string err;
        if (!gCampaign.save(err)) shellErrorBox(widen(err), L"Campaign");
        refresh();
    }
    void addOpenMap() {
        const AppState& app = shellState();
        if (!app.ed || app.ed->path().empty()) return;
        if (!gCampaign.add(app.ed->path())) return setMessage(L"The map is in the campaign already");
        saved();
        list_.selectOnly(int(gCampaign.maps.size()) - 1);
    }
    void addMapFile() {
        ShellFilePick p;
        p.title = L"Add a map to the campaign";
        p.filters = {{L"StarCraft maps (*.scx, *.scm)", L"*.scx;*.scm"}};
        p.initialDir = gCampaign.folder;
        const std::filesystem::path f = shellPickFile(p);
        if (f.empty()) return;
        if (!gCampaign.add(f)) return setMessage(L"The map is in the campaign already");
        saved();
        list_.selectOnly(int(gCampaign.maps.size()) - 1);
    }
    void move(int d) {
        const int i = selected();
        if (i < 0 || i + d < 0 || i + d >= int(gCampaign.maps.size())) return;
        std::swap(gCampaign.maps[size_t(i)], gCampaign.maps[size_t(i + d)]);
        saved();
        list_.selectOnly(i + d);
    }
    void takeOut() {
        const int i = selected();
        if (i < 0) return;
        // (the decisions that the map sets go with it: no other map sets them)
        std::erase_if(gCampaign.decisions, [i](const stardraft::CampaignDecision& d) { return gCampaign.mapIndex(d.map) == i; });
        gCampaign.maps.erase(gCampaign.maps.begin() + i);
        saved();
        if (!gCampaign.maps.empty()) list_.selectOnly(std::min(i, int(gCampaign.maps.size()) - 1));
    }
    void openSelected() {
        const int i = selected();
        if (i >= 0) openAny(gCampaign.mapFile(size_t(i)));
    }
    // The selected map's data or terrain into the open map (one undo step there).
    void copyInto(bool terrain) {
        const int i = selected();
        AppState& app = shellState();
        if (i < 0 || !app.ed || !app.ed->isOpen()) return;
        Editor from(app.data);
        std::string err;
        if (!from.open(gCampaign.mapFile(size_t(i)), err)) return shellErrorBox(widen(err), L"Campaign");
        if (from.isProtectedMap()) return shellErrorBox(L"The map is protected: its data and terrain cannot be copied", L"Campaign");
        const bool ok = terrain ? app.ed->copyTerrain(from.chk(), err) : app.ed->copyMapData(from.chk(), err);
        if (!ok) return shellErrorBox(widen(err), L"Campaign");
        app.dirty = true;
        setMessage((terrain ? L"Copied the terrain of " : L"Copied the data of ") + gCampaign.maps[size_t(i)].filename().wstring() + L" into the open map");
    }

    stardraft::kit::Label title_, note_, decisionsTitle_, targetLabel_, checksTitle_;
    stardraft::kit::Dropdown target_;
    stardraft::kit::ListView list_, decisions_, checks_;
    stardraft::kit::Button addOpen_, addFile_, up_, down_, remove_, open_, copyData_, copyTerrain_, addDecision_, removeDecision_, output_, check_,
        build_;
    std::vector<std::pair<bool, std::wstring>> results_;  // (stops the build, text)
    std::filesystem::path resultsOf_;                     // the campaign of results_
};
CampaignView gCampaignView;

// File > Campaign > New campaign: a folder (made or empty), named after it, with its folders "source" and "output".
void campaignNew() {
    const std::wstring dir = shellPickFolder(L"Select or make a folder for the campaign");
    if (dir.empty()) return;
    stardraft::Campaign c;
    std::string err;
    const std::filesystem::path folder(dir);
    if (!c.create(folder, narrow(folder.filename().wstring()), err)) return shellErrorBox(widen(err), L"New campaign");
    gCampaign = c, gCampaignOpen = true;
    gCampaignView.refresh();
    shellShowCampaignWindow();
}
// File > Campaign > Open campaign: a folder with campaign.json.
void campaignOpen() {
    const std::wstring dir = shellPickFolder(L"Select the campaign's folder");
    if (dir.empty()) return;
    stardraft::Campaign c;
    std::string err;
    if (!c.load(std::filesystem::path(dir), err)) return shellErrorBox(widen(err), L"Open campaign");
    gCampaign = c, gCampaignOpen = true;
    gCampaignView.refresh();
    shellShowCampaignWindow();
}
void campaignShow() {
    if (!gCampaignOpen) return campaignOpen();
    gCampaignView.refresh();
    shellShowCampaignWindow();
}
