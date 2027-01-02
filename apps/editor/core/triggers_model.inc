// The Triggers workspace's program parts (core): the project's trigger set (gTE, core/views_triggers_pane.inc) loaded,
// checked, saved and changed; the tree's commands (TrigTreeProgram, the tree gTrigTree), the clipboard, the templates,
// the undo steps and the two right-button menus as menu models (core/menu_model.inc). Both programs call these; what
// is still each program's own is declared below (main.cpp for Windows, sdl_triggers.inc for the SDL program). Included
// after core/views_triggers_pane.inc (main.cpp: right after it; core.inc: after views_triggers_pick.inc).

// --- What each program gives ----------------------------------------------------------------------------------------
void trigPaneRepaint();        // the pane paints again (core/dock_prefs.inc)
void trigInfoRepaint();        // the info strip under the pane paints again
void trigCodeRefresh(bool force = false);  // the code pane shows the set's code again (when it is open)
bool trigPaneFocused();        // the pane has the keyboard (Ctrl+C / X / V / D act on blocks)
bool trigTreeFocused();        // the tree has the keyboard
void trigFocusTree();          // the tree takes the keyboard
void trigFocusPane();          // the pane takes the keyboard
void trigTreeMenuAt(const std::vector<int>& path);  // the tree's menu at the mouse (trigTreeMenuModel, trigTreeMenuPick)
void showTriggerCode();        // Show the code (the code pane)
// The question before a node is deleted ("Delete the trigger "x"?"): true to delete.
bool trigAskDelete(const std::wstring& question);
// A list picker under `at` (the pane's coordinates): true and `out` when a row was picked.
bool trigPickFromPane(const std::wstring& title, std::vector<ListPickItem> items, draw::Point at, std::string& out);
// The block picker (core/views_triggers_pick.inc); the picked block's id, or "" when none was picked.
std::string showBlockPicker(bool condition, const std::string& startCategory = {}, const std::wstring& search = {});
extern TriggerCall* gTrigEditOverride;  // set: the pickers edit this value block (the text pop-out's chip), not the set
extern std::vector<std::string> gRecentBlocks;  // (core/views_triggers_pick.inc)
void markBlockSeen(const std::string& id);

// --- The tree ---------------------------------------------------------------------------------------------------------

// The tree's program parts (core/views_triggers_tree.inc): the model's nodes and the commands (below).
class TrigTreeProgram final : public TrigTreeHost {
public:
    const TriggerNode* treeNode(const std::vector<int>& path) override;
    void treeSelected(const std::vector<int>& path) override;
    void treeRename(const std::vector<int>& path, const std::string& name) override;
    void treeEditLine() override;
    void treeDelete(const std::vector<int>& path) override;
    void treeMove(const std::vector<int>& from, const std::vector<int>& parent, int index) override;
    void treeMoveAll(const std::vector<std::vector<int>>& from, const std::vector<int>& parent, int index) override;
    void treeMenu(const std::vector<int>& path) override;
};
TrigTreeProgram gTrigTreeProgram;
TrigTreeView gTrigTree(gTrigTreeProgram);
struct TrigClipboard {
    std::vector<TriggerNode> nodes;  // (triggers, variables and folders of the tree, in its order)
    std::vector<TriggerCall> blocks;  // (several: chosen together, in their order)
    bool blockIsCondition = false;
};
TrigClipboard gTrigClip;
void trigCopy(bool cut);
void trigPaste();

// triggersFile and trigMapInfo are defined here only (Build in the core uses them too; it must not define them again).
std::filesystem::path triggersFile(const EudProject& pr) { return stardraft::triggersFileOf(pr); }  // (project_build.h)

// What the checker and the code need from the map: its locations, sounds, units and players (the library's).
std::vector<std::pair<std::string, std::string>> aiProjectScripts();  // (core/views_ai_scripts.inc: name, ID)
std::string aiProjectKeep();  // (core/views_ai_scripts.inc: which game scripts the map keeps)
TriggerMapInfo trigMapInfo() {
    AppState& st = appState();
    if (!st.ed || !st.ed->isOpen()) return TriggerMapInfo{};
    TriggerMapInfo m = stardraft::triggerMapInfo(*st.ed, projectMedia());  // (with the project's music tracks and dot images)
    m.drawPictures = picturesToDraw(), m.pictureDots = 0;
    for (const auto& p : m.drawPictures) m.pictureDots += p.dots;
    for (const auto& [name, id] : aiProjectScripts()) m.aiScripts.push_back(id);  // (Run AI script may run them)
    m.aiKeep = aiProjectKeep();
    // (the unit list flags of the project's units.dat: the Data workspace saves each change to that file)
    if (gTE.project) {
        stardraft::applyProjectUnitFlags(m, st.ed->gameData(), gTE.project->datFile("units"));
        stardraft::applyProjectImages(m, st.ed->gameData(), gTE.project->datFile("images"));
    }
    return m;
}

int gEffectSprites = -1, gEffectsHas = -1;  // effectSprites() and hasEffects(); -1: the triggers changed since

int gTrigDrawingsUnits = 0;  // the map's units at the last check: the plan depends on them (TRG-381)

stardraft::DrawPlan trigDrawings(const TriggerSet& set, const EudProject* pr) {
    const AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return {};
    return stardraft::mapDrawPlan(set, stardraft::drawArt(app.ed->gameData()).get(), stardraft::kDrawPixels, picturesToDraw(), int(app.ed->units().size()), pr && pr->unlimiter(), pr && pr->ownScripts());
}

// What the triggers of a project draw, for the Project page: from its file when the Triggers workspace has not read it
// (read again when the file or the setting changes).
const stardraft::DrawPlan& trigDrawingsOf(const EudProject& pr) {
    if (gTE.project == &pr && !gTE.set.loadFailed) return gTrigDrawings;
    static struct { const EudProject* of = nullptr; std::filesystem::file_time_type time; stardraft::DrawPlan plan; } last;
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(triggersFile(pr), ec);
    if (last.of == &pr && last.time == time) return last.plan;
    TriggerSet file;
    std::string err;
    const bool read = !ec && file.load(triggersFile(pr), err);
    last.of = &pr, last.time = time, last.plan = read ? trigDrawings(file, &pr) : stardraft::DrawPlan{};
    return last.plan;
}

void trigRecheck() {
    gEffectSprites = gEffectsHas = -1;
    gTE.set.publishBlocks();  // (the own blocks: the pickers list them)
    gTE.set.fitCalls();       // (a block that is back, or a pasted use: its values by their names)
    gTrigDrawings = trigDrawings(gTE.set, gTE.project);
    gTrigDrawingsUnits = appState().ed && appState().ed->isOpen() ? int(appState().ed->units().size()) : 0;
    gTE.issues = gTE.set.check(trigMapInfo(), {.turbo = !gTE.project || gTE.project->turbo(), .unlimiter = gTE.project && gTE.project->unlimiter(), .scripts = gTE.project && gTE.project->ownScripts()});
    trigAddGameStop();
}

// A setting of the project's build changed (EUD Turbo): the triggers' problems can be others.
void trigBuildChanged() {
    if (gTE.project) trigRecheck();
}

bool collabTriggersLocked();          // (sdl_collab.inc: the open map is shared: its triggers are read-only)
std::wstring collabTriggersNotice();  // (the reason, in one line)
void trigLockedRevert();              // (below: the set as it was saved last)
bool gTrigRevertPosted = false;

// --- The triggers' file -------------------------------------------------------------------------------------------------
// An edit goes into triggers.json after a pause (kTrigPauseMs with no other edit, at most kTrigWaitMs after the first one):
// a sync program (OneDrive) gets one new file for a row of edits. trigWrite writes it now: before a save of the map, a
// build, another tab, a close and the end of the program (typingFlush, confirmDiscard, closeDocAsked).
// A write that fails is tried again each kTrigRetryMs until it works. At the third failure a message says that the triggers
// are not saved, once until a write works; a Save and a close say it at once (trigSavedOrTold, trigCloseAsk).
constexpr int kTrigPauseMs = 1500, kTrigWaitMs = 10000, kTrigRetryMs = 5000, kTrigFailsTold = 3;
struct TrigFile {
    std::string text;      // the file as it was read or written last ("": there was none)
    bool waiting = false;  // an edit is not in the file yet
    bool timer = false, writing = false;
    int failed = 0;        // writes that failed in a row
    bool told = false;     // the user knows that the triggers are not saved
    std::string asked;     // the other version that the user answered for, and the answer (a write that failed after it)
    bool load = false;
    std::chrono::steady_clock::time_point first{}, last{};  // the edits that wait
} gTrigFile;

bool trigWaiting(const EudProject* pr) { return gTrigFile.waiting && pr && gTE.project == pr; }

// The file was read into the set, or the set comes from it.
void trigFileRead() {
    gTrigFile.waiting = gTrigFile.told = false;
    gTrigFile.failed = 0;
    gTrigFile.asked.clear();
    gTrigFile.text = gTE.project ? wholeFile(triggersFile(*gTE.project)) : std::string();
}

// The message that the triggers are not saved, with the reason: after the edit's own steps, once.
void trigTellNotSaved(const std::wstring& why) {
    if (std::exchange(gTrigFile.told, true)) return;
    shellLogError(why);
    shellAfter(0, [why] { shellWarningBox(why, tr(L"Triggers are not saved")); });
}
// A set that StarDraft does not save over its file (a newer version's, or a file that did not load): an edit says so.
bool trigCannotSave() {
    if (gTE.set.newerFormat())
        trigTellNotSaved(tr(L"A newer version of StarDraft saved triggers.json. Your trigger changes are not saved. Update StarDraft and open the project again."));
    else if (gTE.set.loadFailed)
        trigTellNotSaved(tr(L"StarDraft could not read triggers.json. Your trigger changes are not saved. Close the project and open it again."));
    else return false;
    return true;
}
std::wstring trigWriteFailedText() {
    return tr(L"StarDraft cannot write triggers.json, so your latest trigger changes are not saved.") + std::wstring(L"\r\n\r\n") +
           tr(L"Check if another program, such as OneDrive, uses the file.");
}
void trigWriteTick();
void trigWriteFailed(const std::wstring& error) {
    TrigFile& f = gTrigFile;
    if (++f.failed == 1) shellLogError(error);
    if (f.failed == kTrigFailsTold) trigTellNotSaved(trigWriteFailedText() + L" " + tr(L"StarDraft tries again every 5 seconds."));
    if (!f.timer) f.timer = shellAfter(kTrigRetryMs, trigWriteTick);
}

void buildTriggersReloaded();
// The text menu's page types into the set at once and saves after a short time: gTrigUnsaved until then.
bool gTrigUnsaved = false;
void trigSave();
void trigShowChange();
void trigFlush() {
    if (std::exchange(gTrigUnsaved, false)) trigSave(), trigShowChange();
}

// Writes the edits that wait. When another program changed the file since it was read or written here, the user selects the
// version to use, and the other one stays beside it as a backup (`ask` false: this program's version is used).
void trigWrite(bool ask = true) {
    trigFlush();
    TrigFile& f = gTrigFile;
    if (!f.waiting || f.writing) return;
    if (!gTE.project) return void(f.waiting = false);
    f.writing = true;
    const fs::path file = triggersFile(*gTE.project);
    const std::string mine = gTE.set.text();
    std::string err;
    std::error_code ec;
    bool load = false;
    std::string now;
    if (fs::exists(file, ec) && !readWholeFile(file, now)) {  // (another program holds it: what it wrote is not known yet)
        f.writing = false;
        return trigWriteFailed(tr(L"Could not read ") + file.wstring());
    }
    if (!now.empty() && now != f.text && now != mine) {
        load = now == f.asked ? f.load : ask && shellAskChoice(tr(L"Another program changed triggers.json (") + fileVersionText(file) + L").\r\n\r\n" +
                                         tr(L"Which version do you want to use? The other one stays in the folder as a backup."),
                                     tr(L"File changed on the disk"), {tr(L"Load changed file"), tr(L"Keep my version")}, 1) == 0;
        f.asked = now, f.load = load;
        const fs::path backup = EudProject::backupPath(file, file);
        std::ofstream out(backup, std::ios::binary);
        out << (load ? mine : now);
        out.close();
        if (!out) {  // (nothing is written over without a backup)
            f.writing = false;
            fs::remove(backup, ec);
            return trigWriteFailed(tr(L"Could not write ") + backup.wstring());
        }
        f.text = now;  // (it has its backup: a write that fails below does not ask again)
        shellLogLine(tr(L"Backup of the other version: ") + fs::path(backup).make_preferred().wstring());
    }
    if (load) {
        if (!gTE.set.load(file, err)) shellLogError(trMessage(err));
        gTE.sel.clear();
        trigHistoryReset();
        trigFileRead();
        buildTriggersReloaded();
        trigPaneRepaint();
        trigCodeRefresh();
    } else if (gTE.set.save(file, err)) {
        if (f.failed) setMessage(L"Saved the triggers"), shellLogLine(tr(L"Saved the triggers"));
        f.text = mine, f.waiting = f.told = false, f.failed = 0;
        f.asked.clear();
    } else {
        f.writing = false;
        return trigWriteFailed(trMessage(err));  // (the edits wait)
    }
    f.writing = false;
}

// The edits that cannot be written go into a backup file, before the set goes. Its path ("": there is none).
fs::path trigRescue() {
    const fs::path file = triggersFile(*gTE.project), backup = EudProject::backupPath(file, file);
    std::string err;
    if (!gTE.set.save(backup, err)) return shellLogError(trMessage(err)), fs::path();
    shellLogLine(tr(L"The trigger changes that were not saved are in ") + fs::path(backup).make_preferred().wstring());
    return backup;
}
// A close with edits that cannot be written: Try again, Close anyway (they are in a backup file) or Cancel (false).
bool trigCloseAsk() {
    trigWrite();
    while (gTrigFile.waiting && gTE.project) {
        const fs::path backup = trigRescue();
        const int r = shellAskChoice(trigWriteFailedText() + L"\r\n\r\n" +
                                         (backup.empty() ? tr(L"These changes are lost if you close now.")
                                                         : tr(L"The project folder has a backup with these changes: ") + backup.filename().wstring()),
                                     tr(L"Triggers are not saved"), {tr(L"Try again"), tr(L"Close anyway"), tr(L"Cancel")}, 0);
        if (r == 1) return gTrigFile.waiting = false, true;
        std::error_code ec;
        if (!backup.empty()) fs::remove(backup, ec);  // (the edits are still in the program)
        if (r != 0) return false;
        trigWrite();
    }
    return true;
}
// A Save: true when no edit waits, else the message comes (each time).
bool trigSavedOrTold() {
    if (!gTrigFile.waiting) return true;
    gTrigFile.told = false;
    trigTellNotSaved(trigWriteFailedText() + L" " + tr(L"StarDraft tries again every 5 seconds."));
    return false;
}

void trigWriteTick() {
    TrigFile& f = gTrigFile;
    f.timer = false;
    if (!f.waiting) return;
    if (f.failed) return trigWrite();
    const auto now = std::chrono::steady_clock::now();
    const auto ms = [&](std::chrono::steady_clock::time_point t) { return int(std::chrono::duration_cast<std::chrono::milliseconds>(now - t).count()); };
    const int left = std::min(kTrigPauseMs - ms(f.last), kTrigWaitMs - ms(f.first));
    if (left <= 0) return trigWrite();
    f.timer = shellAfter(left, trigWriteTick);
}
void trigWriteLater() {
    TrigFile& f = gTrigFile;
    f.last = std::chrono::steady_clock::now();
    if (!f.waiting) f.first = f.last;
    f.waiting = true;
    if (f.timer) return;
    f.timer = shellAfter(kTrigPauseMs, trigWriteTick);
    if (!f.timer) trigWrite();  // (no window: now)
}

void trigSave() {
    // A shared map's triggers are read-only (SVC-50): an edit that got through is not saved and goes back. (After the
    // caller's own steps: they can hold the nodes of the set.)
    if (collabTriggersLocked() && gTE.project && !gTrigHist.steps.empty() && gTE.set.text() != gTrigHist.last) {
        setMessage(collabTriggersNotice());
        if (!gTrigRevertPosted) gTrigRevertPosted = true, shellPost([] { trigLockedRevert(); });
        return;
    }
    trigRecheck();
    trigHistoryRecord();
    if (!gTE.project) return;
    if (trigCannotSave()) return setMessage(L"Did not save the triggers");
    trigWriteLater();
}

// Issues of a node (its own and its blocks').
int trigIssueCount(const TriggerNode& n, TriggerIssue::Level level) { return trigIssueCount(n, level, gTE.issues); }

// The tree's label of a node: the name, with what to look at (errors, heavy) after it (core/views_triggers_tree.inc).

// --- The effects ------------------------------------------------------------------------------------------------------
// Drawings and effects (variables of those kinds) are made in the Elements workspace (core/views_elements.inc).
// The tree does not show it, and the blocks name it.
std::string gEffectOpen;     // the element of the triggers that the workspace shows
bool gElementMedia = false;  // it shows a picture of the project instead (projectMedia)
bool effectsShown();         // the workspace shows a drawing or an effect now
void effectsShow();          // the program shows it
bool drawingOpen();          // it shows a drawing, which the pane has (gTE.sel)
// What the Triggers workspace had selected when Elements took the pane: its path and its name (a step in Elements can move it).
struct TrigBack {
    std::vector<int> path;
    std::string name;
} gTrigBack;
bool isEffect(const TriggerNode& n) { return n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Effect; }
bool isElement(const TriggerNode& n) { return isEffect(n) || n.isDrawing(); }
struct EffectAt {
    TriggerNode* node = nullptr;
    std::vector<int> path;
};
// The set's effects and drawings, in their order; only the effects.
std::vector<EffectAt> elementNodes(TriggerSet& set) {
    std::vector<EffectAt> out;
    std::function<void(TriggerNode&, std::vector<int>)> walk = [&](TriggerNode& n, std::vector<int> path) {
        if (isElement(n)) out.push_back({&n, path});
        for (size_t i = 0; i < n.children.size(); ++i) path.push_back(int(i)), walk(n.children[i], path), path.pop_back();
    };
    if (!set.roots.empty()) walk(set.roots[0], {0});
    return out;
}
std::vector<EffectAt> effectNodes(TriggerSet& set) {
    std::vector<EffectAt> out = elementNodes(set);
    std::erase_if(out, [](const EffectAt& e) { return !isEffect(*e.node); });
    return out;
}
// (The Pictures page asks at each paint: counted again after a change of the triggers only.)
bool hasEffects() {
    if (gEffectsHas < 0) gEffectsHas = !effectNodes(gTE.set).empty();
    return gEffectsHas == 1;
}
int effectSprites() {
    if (gEffectSprites >= 0) return gEffectSprites;
    const auto all = effectNodes(gTE.set);
    if (all.empty()) return gEffectSprites = 0;
    const TriggerMapInfo map = trigMapInfo();  // (`turns` reads it)
    const stardraft::EffectTurns turns = stardraft::effectTurnsOf(map);
    int n = 0;
    for (const EffectAt& e : all) n += stardraft::effectPieces(e.node->variable.layers, stardraft::effectShowsInDirection(gTE.set.roots, e.node->name) ? turns : stardraft::EffectTurns{});
    return gEffectSprites = n;
}
bool trigLoadSet();
void trigRefreshTree(std::vector<int> select);
void picturesTriggersLoad() {
    // (a picture can be ready while another map is in front: the open triggers and their undo steps stay)
    if (!activeProject() || projectMedia().pictures.empty()) return;
    if (activeProject() != gTE.project && trigLoadSet()) trigRefreshTree({1});
}
EffectAt elementNamed(const std::string& name) {
    for (EffectAt& e : elementNodes(gTE.set))
        if (e.node->name == name) return e;
    return {};
}
EffectAt effectNamed(const std::string& name) {
    const EffectAt e = elementNamed(name);
    return e.node && isEffect(*e.node) ? e : EffectAt{};
}
// An undo step changed the set from `was`: which parts changed. The effect that is new or other now is the open one.
struct EffectsChange {
    bool effects = false, others = false;
};
EffectsChange effectsChangeFrom(TriggerSet was) {
    const auto split = [](TriggerSet set) {  // (the text of the effects, and of all the rest)
        TriggerSet only = set;
        const auto all = elementNodes(set);
        for (TriggerNode& r : only.roots) r.children.clear();
        for (const EffectAt& e : all) only.roots[0].children.push_back(*e.node);
        std::vector<std::vector<int>> paths;
        for (const EffectAt& e : all) paths.push_back(e.path);
        if (!paths.empty()) set.removeAll(paths);
        set.picturePlaces.clear();  // (a picture's place on the map is the element's)
        return std::pair{only.text(), set.text()};
    };
    if (was.roots.empty() || gTE.set.roots.empty()) return {false, true};
    const auto a = split(was), b = split(gTE.set);
    if (a.first != b.first) {
        const auto before = elementNodes(was);
        for (const EffectAt& e : elementNodes(gTE.set)) {
            TriggerSet one = gTE.set, other = gTE.set;
            const auto old = std::find_if(before.begin(), before.end(), [&](const EffectAt& x) { return x.node->name == e.node->name; });
            if (old != before.end()) {
                *one.at(e.path) = *old->node;
                if (one.text() == other.text()) continue;
            }
            gEffectOpen = e.node->name;
            break;
        }
    }
    return {a.first != b.first, a.second != b.second};
}

// Where the node at `path` of `was` is in the set of now, when the two differ in their effects only.
std::vector<int> pathBesideEffects(TriggerSet& was, const std::vector<int>& path) {
    std::vector<int> to;
    for (size_t k = 0; k < path.size(); ++k) {
        if (k == 0) {
            to.push_back(path[0]);
            continue;
        }
        const TriggerNode* a = was.at({path.begin(), path.begin() + long(k)});
        const TriggerNode* b = gTE.set.at(to);
        if (!a || !b) return {path[0]};
        int nth = 0, i = 0;
        for (int s = 0; s < path[k] && s < int(a->children.size()); ++s) nth += !isElement(a->children[size_t(s)]);
        while (i < int(b->children.size()) && (isElement(b->children[size_t(i)]) || nth-- > 0)) ++i;
        if (i >= int(b->children.size())) return {path[0]};
        to.push_back(i);
    }
    return to;
}

std::wstring trigTreeLabel(const TriggerNode& n) { return trigTreeLabel(n, gTE.issues, !gTE.sel.empty() && gTE.sel[0] == 0); }  // (the selected one)

void trigTreeSelected(const std::vector<int>& path);

// Rebuilds the tree from the model, keeping `select` selected (and its parents open).
// `select` is a copy: callers often pass gTE.sel. As the native tree did, the selection is made again (the pane's
// selection and scroll reset, the code pane follows).
// An element is not in the tree: a selection that lands on one is its category (trigGoTo shows the element), but the drawing
// that the Elements workspace shows stays the pane's.
void trigRefreshTree(std::vector<int> select) {
    const TriggerNode* to = gTE.set.at(select);
    const std::vector<int> tree = to && isElement(*to) ? std::vector<int>{select[0]} : select;
    const bool drawing = to && to->isDrawing() && effectsShown();
    if (drawing && (select != gTE.sel || !elementNamed(gEffectOpen).node)) gEffectOpen = to->name;  // (a new one, or its new name)
    trigRecheck();
    gTrigTree.rebuild(gTE.set, gTE.issues, tree);
    trigTreeSelected(drawing ? select : tree);
}
bool drawingOpen() {
    const TriggerNode* n = effectsShown() ? gTE.set.at(gTE.sel) : nullptr;
    return n && n->isDrawing() && n->name == gEffectOpen;
}
// What the Triggers workspace had selected, where it is now (On map start when it is gone).
std::vector<int> trigBackPath() {
    const TriggerNode* n = gTE.set.at(gTrigBack.path);
    if (n && !isElement(*n) && n->name == gTrigBack.name) return gTrigBack.path;
    if (gTrigBack.path.size() > 1) {
        std::vector<int> at(gTrigBack.path.begin(), gTrigBack.path.end() - 1);
        if (const TriggerNode* p = gTE.set.at(at))
            for (size_t i = 0; i < p->children.size(); ++i)
                if (!isElement(p->children[i]) && p->children[i].name == gTrigBack.name) return at.push_back(int(i)), at;
    }
    return {1};
}
// What the user asked for shows: a node in the tree, an element in the Elements workspace.
void trigGoTo(const std::vector<int>& path) {
    const TriggerNode* n = gTE.set.at(path);
    if (!n || !isElement(*n)) return trigRefreshTree(path);
    gEffectOpen = n->name, gElementMedia = false;
    effectsShow();
}

// A tab with this project closed: the Triggers workspace drops what it holds of it, so a project opened later at the
// same address loads its own triggers.json.
void trigForgetProject(const EudProject* pr) {
    if (trigWaiting(pr)) trigWrite(false);  // (the close wrote them already: a file that could not be written then)
    if (trigWaiting(pr)) trigRescue();
    if (pr && gTE.project == pr) gTrigFile.waiting = false, gTE.project = nullptr, gTE.set = TriggerSet(), gTE.sel.clear(), trigHistoryReset(), gTrigTree.forgetClosed();
}

// The active project's triggers.json, read when the project is not the one loaded (a file that did not load is read
// again). An older format is saved in the current one. True when the set was read (the tree is made again then).
bool trigLoadSet() {
    const EudProject* pr = activeProject();
    if (pr == gTE.project && pr && !gTE.set.loadFailed) return false;
    trigWrite(false);  // (the last project's: another tab wrote them already)
    if (trigWaiting(gTE.project)) {
        const fs::path backup = trigRescue();
        if (!backup.empty()) shellAfter(0, [name = backup.wstring()] { shellWarningBox(tr(L"StarDraft could not write triggers.json. Your latest trigger changes are in ") + name, tr(L"Triggers are not saved")); });
    }
    const bool told = gTrigFile.told && gTE.project == pr;  // (a file that did not load is read again: one message)
    gTE.project = pr;
    gTE.set = TriggerSet();
    gEffectSprites = gEffectsHas = -1;
    gTE.sel.clear(), gTrigBack = {}, gElementMedia = false;
    trigFileRead();
    gTrigFile.told = told;
    std::string err;
    if (pr && !gTE.set.load(triggersFile(*pr), err)) shellLogError(trMessage(err));
    if (pr && gTE.set.newerFormat())
        shellLogError(L"A newer version of StarDraft saved these triggers. The parts that this version can read show here. Saves do not change them, so nothing is lost.");
    else if (pr && (gTE.set.upgradeNames(trigMapInfo()) > 0 || gTE.set.fileVersion < gTE.set.formatVersion()) && std::filesystem::exists(triggersFile(*pr))) {
        if (!gTE.set.save(triggersFile(*pr), err)) shellLogError(trMessage(err));
        else trigFileRead(), shellLogLine(tr(L"triggers.json is now in the current format (version ") + std::to_wstring(gTE.set.formatVersion()) + L")");
    }
    trigHistoryReset();
    gEffectSprites = gEffectsHas = -1;
    return true;
}

// A unique name among the siblings: "Trigger", "Trigger 2", ... (variables: gold, gold2, ...).
std::string trigUniqueName(const TriggerNode& parent, const std::string& base, bool identifier = false) {
    const auto vars = gTE.set.variables();
    std::set<std::string> own;  // (the own blocks: no two in Definitions have one name)
    bool definitions = false;
    std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        definitions |= &n == &parent;
        if (n.kind == TriggerNode::Kind::Trigger) own.insert(n.name);
        for (const auto& c : n.children) walk(c);
    };
    if (!gTE.set.roots.empty()) walk(gTE.set.roots[0]);
    for (int i = 1;; ++i) {
        const std::string n = i == 1 ? base : base + (identifier ? "" : " ") + std::to_string(i);
        const bool taken = std::any_of(parent.children.begin(), parent.children.end(), [&](const TriggerNode& c) { return c.name == n; }) ||
                           (identifier && vars.count(n)) || (definitions && own.count(n));
        if (!taken) return n;
    }
}

// The own blocks at `path` (a trigger, or a folder's) that came into Definitions, by a move, a paste or a copy: no name that
// another one has there. (Their uses are of the block that was there first.)
void trigOwnNamesUnique(const std::vector<int>& path) {
    TriggerNode* node = gTE.set.at(path);
    if (!node || path.empty() || path[0] != 0) return;
    std::set<std::string> names;
    std::function<void(TriggerNode&, bool)> walk = [&](TriggerNode& n, bool change) {
        if (&n == node && !change) return;
        if (n.kind == TriggerNode::Kind::Trigger && !n.isLine()) {
            const std::string base = n.name;
            for (int k = 2; change && names.count(n.name); ++k) n.name = base + " " + std::to_string(k);
            names.insert(n.name);
        }
        for (auto& c : n.children) walk(c, change);
    };
    walk(gTE.set.roots[0], false);
    walk(*node, true);
}

// Where something that is no menu line goes when a line (or a command card's button) is selected: after its menu.
std::vector<int> trigOutOfMenu(std::vector<int> at) {
    if (const TriggerNode* n = gTE.set.at(at); n && n->isLine()) at.pop_back();
    return at;
}
// Whether `line` can be in `n`: a line in a text menu, a button in a command card.
bool trigHolds(const TriggerNode& n, const TriggerNode& line) { return line.isButton() ? n.isCard() : line.isLine() && n.isMenu(); }
// Whether lines can go into the menu that `at` is, or is a line of (with a message when they cannot). `button`: a command card's.
bool trigLinesFit(const std::vector<int>& at, size_t count, bool button) {
    const TriggerNode* n = gTE.set.at(at);
    if (n && n->isLine()) n = gTE.set.at(std::vector<int>(at.begin(), at.end() - 1));
    if (button) {
        if (!n || !n->isCard()) return setMessage(L"Select a command card first"), false;
        if (n->children.size() + count > size_t(TriggerVariable::kCardPlaces)) return setMessage(L"A command card has at most 9 buttons"), false;
        return true;
    }
    if (!n || !n->isMenu()) return setMessage(L"Select a text menu first"), false;
    if (n->children.size() + count > size_t(TriggerVariable::kMenuLines)) return setMessage(L"A text menu has at most 11 lines"), false;
    return true;
}
// A button that goes into a card: in its own place, or the first free one when a button is there. Returns its index.
int trigPlaceButton(const TriggerNode& card, TriggerNode& button) {
    int place = button.buttonPlace();
    for (int p = 1; card.buttonAt(place) && p <= TriggerVariable::kCardPlaces; ++p)
        if (!card.buttonAt(p)) place = p;
    button.line[0].args[TriggerNode::ButtonPlace] = std::to_string(place);
    return TriggerSet::cardIndex(card, place);
}

// Inserts a node: inside a category or folder, or after a trigger or variable (in its parent). Returns its path.
std::vector<int> trigInsertNode(std::vector<int> at, TriggerNode node) {  // (a menu line: in a text menu, or after a line)
    if (!node.isLine()) at = trigOutOfMenu(std::move(at));
    TriggerNode* n = gTE.set.at(at);
    if (!n) return {};
    std::vector<int> parent = at;
    int index = -1;
    if (n->kind == TriggerNode::Kind::Trigger || (n->kind == TriggerNode::Kind::Variable && !trigHolds(*n, node))) parent.pop_back(), index = at.back() + 1;
    TriggerNode* p = gTE.set.at(parent);
    if (node.isButton()) index = trigPlaceButton(*p, node);
    if (index < 0) index = int(p->children.size());
    p->children.insert(p->children.begin() + index, std::move(node));
    std::vector<int> path = parent;
    path.push_back(index);
    trigOwnNamesUnique(path);
    return path;
}

void trigAdd(std::vector<int> at, bool folder) {
    at = trigOutOfMenu(std::move(at));
    TriggerNode* n = gTE.set.at(at);
    if (!n) return;
    const TriggerNode* parent = n->kind == TriggerNode::Kind::Trigger || n->kind == TriggerNode::Kind::Variable
                                    ? gTE.set.at(std::vector<int>(at.begin(), at.end() - 1))
                                    : n;
    const std::vector<int> path = trigInsertNode(at, folder ? TriggerSet::newFolder(trigUniqueName(*parent, "New folder"))
                                                            : TriggerSet::newTrigger(trigUniqueName(*parent, "New trigger")));
    trigSave();
    trigRefreshTree(path);
    if (!gSelfTest) gTrigTree.startRename(gTrigTree.selected());
}

// A block of the map's own, in Definitions: a value starts with Return a value.
void trigAddOwn(std::vector<int> at, TriggerNode::Own own) {
    at = trigOutOfMenu(std::move(at));
    TriggerNode* n = gTE.set.at(at);
    if (!n) return;
    const bool leaf = n->kind == TriggerNode::Kind::Trigger || n->kind == TriggerNode::Kind::Variable;
    const TriggerNode* parent = leaf ? gTE.set.at(std::vector<int>(at.begin(), at.end() - 1)) : n;
    TriggerNode node = TriggerSet::newTrigger(
        trigUniqueName(*parent, own == TriggerNode::Own::Condition ? "New condition" : own == TriggerNode::Own::Value ? "New value" : "New action"));
    node.own = own;
    if (own == TriggerNode::Own::Value) node.actions.push_back(TriggerCall::make(*TriggerDef::find("act.return")));
    const std::vector<int> path = trigInsertNode(at, std::move(node));
    trigSave();
    trigRefreshTree(path);
    if (!gSelfTest) gTrigTree.startRename(gTrigTree.selected());
}
// The effect that a block names ("": none).
std::string trigEffectOf(const TriggerCall& call) {
    const TriggerDef* d = TriggerDef::find(call.def);
    for (size_t i = 0; d && i < d->params.size() && i < call.args.size(); ++i)
        if (d->params[i].type == "EffectTarget") return call.args[i];
    return {};
}
// Shows the own block that `call` uses, or its effect.
bool trigShowDefinition(const TriggerCall& call) {
    if (const EffectAt e = effectNamed(trigEffectOf(call)); e.node) return trigGoTo(e.path), true;
    if (call.def.rfind(TriggerDef::kOwnPrefix, 0) != 0 || gTE.set.roots.empty()) return false;
    const std::string name = call.def.substr(std::strlen(TriggerDef::kOwnPrefix));
    std::vector<int> path = {0};
    std::function<bool(const TriggerNode&)> find = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) return n.name == name;
        for (size_t i = 0; i < n.children.size(); ++i) {
            path.push_back(int(i));
            if (find(n.children[i])) return true;
            path.pop_back();
        }
        return false;
    };
    if (!find(gTE.set.roots[0])) return false;
    trigRefreshTree(path);
    return true;
}

// The name that a variable or a parameter of this type starts with ("" when it has none).
std::string trigTypeBaseName(const std::string& type) {
    static const std::map<std::string, const char*> names = {
        {"Number", "amount"}, {"Player", "player"}, {"UnitType", "unitType"}, {"Location", "place"}, {"UnitRef", "unit"}, {"Switch", "switchNumber"},
        {"YesNo", "yes"}, {"Text", "text"}, {"Dat:upgrades", "upgrade"}, {"Dat:techdata", "tech"}, {"Dat:weapons", "weapon"}, {"Dat:flingy", "flingy"},
        {"Dat:sprites", "sprite"}, {"Dat:images", "image"}, {"Dat:orders", "order"}, {"Dat:sfxdata", "sound"}, {"Dat:portdata", "portrait"}};
    const auto it = names.find(type);
    return it != names.end() ? it->second : "";
}

// `what`: the value of an item of trigVariableKindItems.
void trigAddVariable(std::vector<int> at, const std::string& what) {
    at = trigOutOfMenu(std::move(at));
    static const char* bases[] = {"number", "flag", "perPlayer", "list", "unit", "CONSTANT", "text", "units", "timer", "menu", "card", "effect", "code", "drawing"};
    static_assert(std::size(bases) == TriggerVariable::kKinds, "a name for each kind of variable");
    TriggerNode* n = gTE.set.at(at);
    if (!n) return;
    const TriggerNode* parent = n->kind == TriggerNode::Kind::Trigger || n->kind == TriggerNode::Kind::Variable
                                    ? gTE.set.at(std::vector<int>(at.begin(), at.end() - 1))
                                    : n;
    const bool typed = !trigIsNumberText(what);
    const int kind = typed ? 0 : std::clamp(std::atoi(what.c_str()), 0, TriggerVariable::kKinds - 1);
    const std::string name = trigUniqueName(*parent, typed ? trigTypeBaseName(what) : bases[kind], true);
    const std::vector<int> path = trigInsertNode(at, typed ? TriggerSet::newParam(name, what) : TriggerSet::newVariable(name, TriggerVariable::Kind(kind)));
    trigSave();
    trigRefreshTree(path);
    setMessage(L"Added a variable. Press F2 to rename it.");
    if (!gSelfTest) gTrigTree.startRename(gTrigTree.selected());
}

// A new effect ("": the triggers cannot change now). The caller saves it (trigSave) or shows it. It goes to the end of
// Definitions: no other node gets another path.
std::string elementAdd(TriggerNode node, const char* base) {
    if (gTE.set.roots.empty() || !gTE.project) return {};
    if (collabTriggersLocked()) return setMessage(collabTriggersNotice()), std::string();
    while (!node.name.empty() && std::isdigit(static_cast<unsigned char>(node.name.back()))) node.name.pop_back();  // (effect2: the next number)
    if (node.name.empty()) node.name = base;
    gElementMedia = false;
    node.name = trigUniqueName(gTE.set.roots[0], node.name, true);
    gTE.set.roots[0].children.push_back(std::move(node));
    return gEffectOpen = gTE.set.roots[0].children.back().name;
}
// A slot with one drawing left is that drawing's own again.
void elementSlotsTidy() {
    std::map<std::string, std::vector<TriggerNode*>> slots;
    for (const EffectAt& e : elementNodes(gTE.set))
        if (!e.node->variable.slot.empty()) slots[e.node->variable.slot].push_back(e.node);
    for (auto& [name, in] : slots)
        if (in.size() < 2) in[0]->variable.slot.clear();
}
std::string effectAdd(TriggerNode node = TriggerSet::newVariable("effect", TriggerVariable::Kind::Effect)) { return elementAdd(std::move(node), "effect"); }
void effectNew() {
    if (!effectAdd().empty()) trigSave(), trigRefreshTree(gTE.sel);
}
// A copy is beside what it was made from, and of a slot only one element shows at map start.
void elementCopyPlace(TriggerNode& copy, int dx = 16, int dy = 16) {
    ElementPlace& p = copy.variable.place;
    const int w = p.screen ? 632 : 8191, h = p.screen ? 472 : 8191;  // (the smallest screen of a player is 640 x 480)
    if (p.on) p.x = std::clamp(p.x + dx, 0, w), p.y = std::clamp(p.y + dy, 0, h), p.atStart = p.atStart && copy.variable.slot.empty();
}
void effectDuplicate(const std::string& name) {
    const EffectAt e = elementNamed(name);
    if (!e.node) return;
    TriggerNode copy = *e.node;
    elementCopyPlace(copy);
    if (!effectAdd(std::move(copy)).empty()) trigSave(), trigRefreshTree(gTE.sel);
}
void effectDelete(const std::string& name) {
    const auto all = elementNodes(gTE.set);
    const auto at = std::find_if(all.begin(), all.end(), [&](const EffectAt& e) { return e.node->name == name; });
    if (at == all.end()) return;
    if (collabTriggersLocked()) return setMessage(collabTriggersNotice());
    const auto next = at + 1 != all.end() ? at + 1 : at != all.begin() ? at - 1 : at;  // (the one that shows then)
    gEffectOpen = next->node->name;
    std::vector<int> sel = gTE.sel;  // (what the tree has selected can come after it)
    const std::vector<int> path = at->path;
    const size_t k = path.size() - 1;
    if (sel.size() > k && std::equal(path.begin(), path.end() - 1, sel.begin()) && sel[k] > path[k]) --sel[k];
    gTE.set.removeAll({path});
    elementSlotsTidy();
    gTE.sel = sel;
    trigSave();
    trigRefreshTree(sel);
}
bool trigRenameNode(std::vector<int> path, const std::string& name);
void effectRename(const std::string& name, const std::string& to) {
    const EffectAt e = elementNamed(name);
    if (!e.node || name == to) return;
    if (collabTriggersLocked()) return setMessage(collabTriggersNotice());
    const std::vector<int> sel = gTE.sel;
    if (trigRenameNode(e.path, to)) gEffectOpen = to;
    trigRefreshTree(sel);
}

// --- Templates: ready-made triggers to start from --------------------------------------------------------------

TriggerCall trigMake(const char* id) { return TriggerCall::make(*TriggerDef::find(id)); }
TriggerCall trigMake(const char* id, std::vector<std::string> args) {
    TriggerCall c = trigMake(id);
    for (size_t i = 0; i < args.size() && i < c.args.size(); ++i)
        if (!args[i].empty()) c.args[i] = args[i];
    return c;
}

// The templates are in the library (triggerTemplates); the tree's menus and the empty category list them.
struct TrigTemplate {
    std::wstring title, about;
    int category;  // where it goes: 1 On map start, 2 On every trigger cycle
    std::function<TriggerNode()> make;
};
const std::vector<TrigTemplate>& trigTemplates() {
    static const std::vector<TrigTemplate> t = [] {
        std::vector<TrigTemplate> out;
        for (const auto& tp : triggerTemplates()) {
            const TriggerNode node = tp.node;
            out.push_back({widen(tp.title), widen(tp.about), tp.category, [node] { return node; }});
        }
        return out;
    }();
    return t;
}

void trigAddTemplate(size_t i) {
    const auto& tp = trigTemplates()[i];
    TriggerNode node = tp.make();
    TriggerNode& cat = gTE.set.roots[size_t(tp.category)];
    node.name = trigUniqueName(cat, node.name);
    cat.children.push_back(std::move(node));
    const std::vector<int> path = {tp.category, int(cat.children.size()) - 1};
    trigSave();
    trigRefreshTree(path);
    setMessage(std::wstring(L"Added from a template: ") + tp.title);
}

void trigDelete(const std::vector<int>& path) {
    TriggerNode* n = gTE.set.at(path);
    if (!n || path.size() < 2) return;
    if (const auto all = gTrigTree.chosenPaths(); all.size() > 1 && path == gTE.sel) {  // (several chosen together)
        if (!gSelfTest && !trigAskDelete(tr(L"Delete the ") + std::to_wstring(all.size()) + tr(L" selected items?"))) return;
        gTE.set.removeAll(all);
        trigSave();
        trigRefreshTree(std::vector<int>(all[0].begin(), all[0].end() - 1));
        return;
    }
    if (!gSelfTest) {
        const std::wstring what = n->kind == TriggerNode::Kind::Folder ? L"the folder \"" + widen(n->name) + L"\" and everything in it"
                                : n->kind == TriggerNode::Kind::Variable ? tr(L"the variable \"") + widen(n->name) + L"\""
                                : tr(n->isButton() ? L"the button \"" : n->isLine() ? L"the line \"" : L"the trigger \"") + widen(n->shownName()) + L"\"";
        if (!trigAskDelete(tr(L"Delete ") + what + L"?")) return;
    }
    gTE.set.remove(path);
    trigSave();
    trigRefreshTree(std::vector<int>(path.begin(), path.end() - 1));
}

// --- The tree's menu --------------------------------------------------------------------------------------------------
enum { kTrigTreeNewTrigger = 1, kTrigTreeNewFolder, kTrigTreeRename, kTrigTreeDelete, kTrigTreeToggle, kTrigTreeDuplicate, kTrigTreeCopy,
       kTrigTreeCut, kTrigTreePaste, kTrigTreeFind, kTrigTreeNewOwn = 50, kTrigTreeNewVar = 100, kTrigTreeTemplate = 200 };

// What a node is to the values that can name it: a variable, or a trigger in Definitions.
std::optional<TriggerObjectRef> trigNodeObject(const std::vector<int>& path) {
    const TriggerNode* n = gTE.set.at(path);
    if (!n || n->isLine() || (n->kind != TriggerNode::Kind::Variable && (n->kind != TriggerNode::Kind::Trigger || path[0] != 0))) return std::nullopt;
    TriggerObjectRef o;
    o.kind = n->kind == TriggerNode::Kind::Variable ? TriggerObjectRef::Kind::Variable : TriggerObjectRef::Kind::Trigger;
    o.name = n->name;
    return o;
}
void trigFind(std::optional<TriggerObjectRef> only, const std::wstring& name);  // (core/views_trigger_quick.inc)

// The tree's right-button menu of the node at `path` (empty: no node).
std::wstring trigCapital(std::wstring s) {
    if (!s.empty()) s[0] = wchar_t(towupper(s[0]));
    return s;
}
MenuModel trigTreeMenuModel(const std::vector<int>& path) {
    const TriggerNode* n = gTE.set.at(path);
    if (!n) return {};
    MenuModel m;
    if (path[0] == 0)  // Definitions: blocks of the map's own
        m = {menuItem(kTrigTreeNewOwn, L"New &action"), menuItem(kTrigTreeNewOwn + 1, L"New c&ondition"), menuItem(kTrigTreeNewOwn + 2, L"New va&lue")};
    else m = {menuItem(kTrigTreeNewTrigger, L"New &trigger")};
    MenuModel tpl;
    for (size_t i = 0; i < trigTemplates().size(); ++i) tpl.push_back(menuItem(kTrigTreeTemplate + int(i), trigTemplates()[i].title));
    m.push_back(menuPopup(L"New trigger from a te&mplate", std::move(tpl)));
    m.push_back(menuItem(kTrigTreeNewFolder, L"New &folder"));
    if (path[0] == 0) {  // variables live in Definitions
        MenuModel vars, data;  // (unit groups: hidden; a map that has one keeps it)
        const std::vector<ListPickItem> kinds = trigVariableKindItems(false);
        for (size_t k = 0; k < kinds.size(); ++k) {
            const bool dat = kinds[k].value.rfind("Dat:", 0) == 0;
            if (!dat && !data.empty()) vars.push_back(menuPopup(L"Game data", std::exchange(data, {})));
            (dat ? data : vars).push_back(menuItem(kTrigTreeNewVar + int(k), trigCapital(kinds[k].label)));
        }
        m.push_back(menuPopup(L"New &variable", std::move(vars)));
    }
    const size_t chosen = path == gTE.sel ? gTrigTree.chosenPaths().size() : 1;
    m.push_back(menuSeparator());
    if (n->kind != TriggerNode::Kind::Category) {
        m.push_back(menuItem(kTrigTreeCopy, L"&Copy", L"Ctrl+C"));
        m.push_back(menuItem(kTrigTreeCut, L"Cu&t", L"Ctrl+X"));
    }
    m.push_back(menuItem(kTrigTreePaste, L"&Paste", L"Ctrl+V", gTrigClip.nodes.empty()));
    if (n->kind != TriggerNode::Kind::Category) {
        m.push_back(menuSeparator());
        if (chosen == 1) m.push_back(menuItem(kTrigTreeRename, L"&Rename", L"F2"));
        if (const auto o = trigNodeObject(path); o && chosen == 1)  // (TRG-139: with the number of uses)
            m.push_back(menuItem(kTrigTreeFind, tr(L"&Find in triggers (") + std::to_wstring(triggerUsesOf(gTE.set, *o).size()) + L")\x2026"));
        if (n->kind == TriggerNode::Kind::Trigger) {
            m.push_back(menuItem(kTrigTreeDuplicate, L"D&uplicate", L"Ctrl+D"));
            m.push_back(menuItem(kTrigTreeToggle, n->enabled ? L"Turn &off" : L"Turn &on"));
        }
        m.push_back(menuItem(kTrigTreeDelete, L"De&lete", L"Del"));
    }
    return m;
}

// What the tree menu's item `pick` does (0: none was picked).
void trigTreeMenuPick(const std::vector<int>& path, int pick) {
    TriggerNode* n = gTE.set.at(path);
    if (!n) return;
    if (pick >= kTrigTreeTemplate && pick < kTrigTreeTemplate + 50) return trigAddTemplate(size_t(pick - kTrigTreeTemplate));
    if (pick >= kTrigTreeNewOwn && pick < kTrigTreeNewOwn + 3) return trigAddOwn(path, TriggerNode::Own(pick - kTrigTreeNewOwn));
    if (const auto kinds = trigVariableKindItems(false); pick >= kTrigTreeNewVar && pick < kTrigTreeNewVar + int(kinds.size()))
        return trigAddVariable(path, kinds[size_t(pick - kTrigTreeNewVar)].value);
    switch (pick) {
    case kTrigTreeNewTrigger: trigAdd(path, false); break;
    case kTrigTreeNewFolder: trigAdd(path, true); break;
    case kTrigTreeRename: gTrigTree.startRename(gTrigTree.selected()); break;
    case kTrigTreeDelete: trigDelete(path); break;
    case kTrigTreeCopy: trigFocusTree(), trigCopy(false); break;
    case kTrigTreeCut: trigFocusTree(), trigCopy(true); break;
    case kTrigTreePaste:
        if (path != gTE.sel) trigRefreshTree(path);  // (the menu of the empty space: into that category)
        trigFocusTree(), trigPaste();
        break;
    case kTrigTreeFind:
        if (const auto o = trigNodeObject(path)) trigFind(o, widen(n->name));
        break;
    case kTrigTreeToggle:
        if (const auto all = gTrigTree.chosenPaths(); all.size() > 1 && path == gTE.sel) {
            const bool on = !n->enabled;
            for (const auto& p : all)
                if (TriggerNode* k = gTE.set.at(p); k && k->kind != TriggerNode::Kind::Variable) k->enabled = on;
            trigSave(), trigRefreshTree(path), gTrigTree.choose(all);
            break;
        }
        n->enabled = !n->enabled;
        trigSave(), trigRefreshTree(path);
        break;
    case kTrigTreeDuplicate: trigFocusTree(), trigCopy(false), trigPaste(); break;
    }
}

// Renames a trigger, folder or variable (a variable's uses follow). False, with a message, when the name cannot be.
bool trigRenameNode(std::vector<int> path, const std::string& name) {
    TriggerNode* n = gTE.set.at(path);
    if (!n || name.empty() || n->kind == TriggerNode::Kind::Category) return false;
    if (name == n->name) return true;
    if (n->kind == TriggerNode::Kind::Variable) {
        const bool ok = (std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_') &&
                        std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
        if (!ok) {
            setMessage(tr(L"Use only letters, digits and _ in a variable name. Not accepted: ") + widen(name) + tr(L" was not taken"));
            return false;
        }
        const auto local = [&](const TriggerNode& r) {
            const auto l = TriggerSet::localsIn(r);
            return std::any_of(l.begin(), l.end(), [&](const TriggerNode& k) { return k.name == name; });
        };
        if (gTE.set.variables().count(name) || std::any_of(gTE.set.roots.begin(), gTE.set.roots.end(), local)) {
            setMessage(tr(L"There is already a variable with the name ") + widen(name));
            return false;
        }
        const int uses = gTE.set.renameVariable(n->name, name);
        setMessage(tr(isElement(*n) ? L"Renamed the element and " : L"Renamed the variable and ") + std::to_wstring(uses) + tr(L" uses of it"));
    } else if (n->kind == TriggerNode::Kind::Trigger && !path.empty() && path[0] == 0) {  // a trigger in Definitions: its uses too
        if (const TriggerDef* other = TriggerDef::find(TriggerDef::kOwnPrefix + name); other && other->own) {
            setMessage(tr(L"Another block in Definitions has this name: ") + widen(name));
            return false;
        }
        int same = 0;  // (two with one name, from an older file: only this one gets the name, the uses stay with the other)
        std::function<void(const TriggerNode&)> count = [&](const TriggerNode& k) {
            same += k.kind == TriggerNode::Kind::Trigger && k.name == n->name;
            for (const auto& c : k.children) count(c);
        };
        count(gTE.set.roots[0]);
        if (same > 1) n->name = name;
        const int uses = same > 1 ? 0 : gTE.set.renameTrigger(n->name, name);
        if (uses) setMessage(tr(L"Renamed the block and ") + std::to_wstring(uses) + tr(L" uses of it"));
    } else {
        n->name = name;
    }
    trigSave();
    trigRefreshTree(path);
    return true;
}

// Undo and redo in the Triggers workspace: the set as it was, with what was selected when it changed.
// The step itself is trigHistoryStep (core/views_triggers_pane.inc); this saves the file and shows it. `steps`: that
// many steps at once (the undo history's jump), with one save at the end.
bool trigUndo(bool redo, size_t steps = 1) {
    if (collabTriggersLocked()) return setMessage(collabTriggersNotice()), false;  // (read-only: trigSave)
    trigFlush();
    std::vector<int> sel;
    TriggerSet was = gTE.set;
    const std::vector<int> old = gTE.sel;
    if (!trigHistoryStep(redo, sel)) return false;
    for (size_t done = 1; done < steps && trigHistoryStep(redo, sel);) ++done;
    if (!effectsChangeFrom(was).others && !old.empty()) sel = pathBesideEffects(was, old);  // (what is selected stays so)
    if (!trigCannotSave()) trigWriteLater();
    trigRecheck();
    trigRefreshTree(gTE.set.at(sel) ? sel : std::vector<int>{1});
    trigPaneRepaint();
    trigCodeRefresh();
    setMessage(redo ? L"Redo" : L"Undo");
    return true;
}

// --check trigfile:FILE (a project): an edit waits and is written later (PRJ-126); then FILE's bytes go over triggers.json,
// as another program writes it, and an edit asks which version to use (PRJ-127; --box gives the answer).
void trigFileTest(const std::string& with) {
    trigLoadSet();
    if (!gTE.project || gTE.set.roots.size() < 2) return (void)std::printf("trigfile: no project (WRONG)\n");
    const fs::path file = triggersFile(*gTE.project);
    const auto edit = [](const char* name) {
        TriggerNode n;
        n.kind = TriggerNode::Kind::Trigger, n.name = name;
        gTE.set.roots[1].children.push_back(n);
        trigSave();
    };
    const auto has = [](const std::string& text, const char* name) { return text.find(name) != std::string::npos; };
    edit("First edit"), edit("Second edit");
    const bool waits = trigWaiting(gTE.project) && !has(wholeFile(file), "First edit");
    trigWrite();
    const bool written = !trigWaiting(gTE.project) && has(wholeFile(file), "First edit") && has(wholeFile(file), "Second edit");
    std::printf("trigfile: the edits %s, then %s\n", waits ? "wait" : "do not wait (WRONG)", written ? "are in the file" : "are not in the file (WRONG)");
    fs::path from = fs::u8path(with);
    if (from.extension() == ".stardraft") from.replace_filename("triggers.json");  // (a project: its triggers)
    const std::string other = wholeFile(from);
    std::ofstream(file, std::ios::binary) << other;
    edit("Third edit");
    trigWrite();
    const std::string now = wholeFile(file);
    int mine = 0, theirs = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(file.parent_path(), ec))
        if (e.path().filename().string().rfind("triggers (backup ", 0) == 0) {
            const std::string text = wholeFile(e.path());
            mine += has(text, "Third edit"), theirs += text == other;
        }
    std::printf("trigfile: the file has %s, the set has %s, backups: %d of the edits, %d of the other version%s\n", now == other ? "the other version" : "the edits",
                has(gTE.set.text(), "Third edit") ? "the edits" : "the other version", mine, theirs,
                (now == other) == (mine == 1 && theirs == 0) && (now == other) != has(gTE.set.text(), "Third edit") ? "" : " (WRONG)");
    // A file that cannot be written (a folder has its place): the edit waits, the third failure says so, and a write that
    // works again saves it.
    fs::path held = file;
    held += ".held";
    fs::rename(file, held, ec);
    fs::create_directories(file / "x", ec);
    edit("Fourth edit");
    trigWrite();
    const bool quiet = trigWaiting(gTE.project) && !gTrigFile.told;
    trigWrite(), trigWrite();
    const bool told = trigWaiting(gTE.project) && gTrigFile.told;
    const fs::path kept = trigRescue();
    const bool rescued = !kept.empty() && has(wholeFile(kept), "Fourth edit");
    fs::remove_all(file, ec);
    fs::rename(held, file, ec);
    trigWrite();
    std::printf("trigfile: a write that fails %s, %s, %s, then %s\n", quiet ? "waits" : "does not wait (WRONG)", told ? "says so" : "says nothing (WRONG)",
                rescued ? "goes into a backup" : "has no backup (WRONG)",
                !trigWaiting(gTE.project) && !gTrigFile.told && has(wholeFile(file), "Fourth edit") ? "is in the file" : "is not in the file (WRONG)");
}

// A shared map's triggers: the set goes back to the one saved last (trigSave refused the edit), with its tree.
void trigLockedRevert() {
    gTrigRevertPosted = false;
    if (gTrigHist.steps.empty() || gTE.set.text() == gTrigHist.last) return;
    gTE.set = gTrigHist.steps[gTrigHist.at].first;
    trigUnmark(), gTP.sel = {}, gTP.focus = {}, gTP.focus.ref.index = -1;
    trigRecheck();
    trigRefreshTree(gTE.set.at(gTE.sel) ? gTE.sel : std::vector<int>{1});
    trigPaneRepaint();
    trigCodeRefresh();
}

// --- The pane's changes -------------------------------------------------------------------------------------------------

void trigChanged() {
    if (gTrigEditOverride) return;  // a chip's value in the text pop-out: kept there until OK
    trigSave();
    trigShowChange();
}
// The code pane, the tree and the pane after a change of the selected node.
void trigShowChange() {
    trigCodeRefresh();
    // The tree's labels carry the issue counts.
    if (TriggerNode* n = trigSelectedNode()) gTrigTree.relabelSelected(trigTreeLabel(*n));
    trigPaneRepaint();
    trigInfoRepaint();
}

// Inserts at a list position; a list holding only Do nothing (or Always) has it replaced.
void trigInsert(TriggerNode& t, const TrigListRef& ref, int at, TriggerCall call) {
    std::vector<TriggerCall>* list = trigResolve(t, ref);
    if (!list) return;
    trigNamePart(t, call);
    for (const char* placeholder : {"act.donothing", "cond.always"})
        if (list->size() == 1 && (*list)[0].def == placeholder && call.def != placeholder) list->clear(), at = 0;
    at = std::clamp(at, 0, int(list->size()));
    list->insert(list->begin() + at, std::move(call));
    trigUnmark();
    gTP.sel = {ref, at};
}

// Several blocks at `at`, one after the other: they are the chosen ones then.
void trigInsertAll(TriggerNode& t, const TrigListRef& ref, int at, std::vector<TriggerCall> calls) {
    std::set<int> places;
    for (TriggerCall& call : calls) {
        trigInsert(t, ref, at, std::move(call));
        places.insert(gTP.sel.index);
        at = gTP.sel.index + 1;
    }
    trigMark(ref, places);
}

// The blocks that a drawing has: its parts.
std::vector<const TriggerDef*> trigDrawParts() { return {TriggerDef::find("act.drawtext"), TriggerDef::find("act.drawicon"), TriggerDef::find("act.drawbox"), TriggerDef::find("act.drawbutton")}; }
// Whether a list has the parts of a drawing.
bool trigHasParts(const TriggerNode* t, const TrigListRef& ref) { return t && t->isDrawing() && ref.via.empty(); }
// The block picker for the selected trigger; for the parts of a drawing, a list of them under the add row ("": none).
std::string trigPickBlock(bool condition, const std::wstring& search = {}, bool parts = false) {
    if (!parts) return showBlockPicker(condition, {}, search);
    std::vector<ListPickItem> items;
    for (const TriggerDef* d : trigDrawParts()) items.push_back({tr(widen(d->title)), L"", d->id});
    std::string id;
    const draw::Point at = gTP.adds.empty() ? draw::Point{scale(20), scale(20)} : draw::Point{gTP.adds.back().r.left, gTP.adds.back().r.bottom};
    return trigPickFromPane(tr(L"Add part"), std::move(items), at, id) ? id : "";
}

void trigAddTo(TrigListRef ref, int at, const TriggerDef& d) {
    TriggerNode* t = trigSelected();
    if (!t) return;
    markBlockSeen(d.id);
    std::erase(gRecentBlocks, d.id);
    gRecentBlocks.insert(gRecentBlocks.begin(), d.id);
    if (gRecentBlocks.size() > 10) gRecentBlocks.resize(10);
    TriggerCall call = trigNewCall(d);
    trigNameLocal(*t, call);
    trigInsert(*t, ref, at, std::move(call));
    if (ref.via.empty()) gTP.collapsed[ref.list] = false;
    trigChanged();
    setMessage(tr(L"Added ") + tr(widen(d.title)));
}

// Opens the block picker for a list, adding the pick at `at` (-1: the end).
// `ref` is a copy: the picker repaints the pane, which rebuilds the hit lists it may come from.
void trigAddWithPicker(TrigListRef ref, int at) {
    TriggerNode* t = trigSelected();
    if (!t) return;
    const std::string id = trigPickBlock(trigListIsCondition(*t, ref), {}, trigHasParts(t, ref));
    if (id.empty()) return;
    t = trigSelected();
    std::vector<TriggerCall>* list = t ? trigResolve(*t, ref) : nullptr;
    if (list) trigAddTo(ref, at < 0 ? int(list->size()) : at, *TriggerDef::find(id));
}

// Where pasted or added blocks go: after the selected block when it is of the same kind, else the end of the
// trigger's conditions or actions.
std::pair<TrigListRef, int> trigAddTarget(bool condition) {
    TriggerNode* t = trigSelected();
    if (t && t->isDrawing()) condition = false;
    if (t && trigBlock(*t, gTP.sel) && trigListIsCondition(*t, gTP.sel.list) == condition) return {gTP.sel.list, trigChosen(t).back() + 1};
    const TrigListRef top{{}, condition ? 0 : 1};
    return {top, t ? int(trigResolve(*t, top)->size()) : 0};
}

void trigMoveLine(int delta) {
    TriggerNode* t = trigSelected();
    if (!t || !trigBlock(*t, gTP.sel)) return;
    std::vector<TriggerCall>& list = *trigResolve(*t, gTP.sel.list);
    const std::vector<int> at = trigChosen(t);  // (several: each one place on, until the first or last is at the end)
    if (at.front() + delta < 0 || at.back() + delta >= int(list.size())) return;
    const int sel = gTP.sel.index + delta;
    std::set<int> now;
    for (size_t k = 0; k < at.size(); ++k) {
        const int i = delta < 0 ? at[k] : at[at.size() - 1 - k];
        std::swap(list[size_t(i)], list[size_t(i + delta)]);
        now.insert(i + delta);
    }
    trigMark(gTP.sel.list, now);
    gTP.sel.index = sel;
    if (!gTP.marks.empty()) gTP.marksOf = gTP.sel;
    trigChanged();
}

void trigDeleteLine() {
    TriggerNode* t = trigSelected();
    if (!t || !trigBlock(*t, gTP.sel)) return;
    std::vector<TriggerCall>& list = *trigResolve(*t, gTP.sel.list);
    const std::vector<int> at = trigChosen(t);
    for (size_t k = at.size(); k-- > 0;) list.erase(list.begin() + at[k]);
    gTP.sel = {};
    trigUnmark();
    trigChanged();
}

// A dragged block dropped where gTP.dropList and gTP.dropIdx say.
void trigDrop() {
    TriggerNode* t = trigSelected();
    TriggerCall* src = t && gTP.dropIdx >= 0 ? trigBlock(*t, gTP.drag) : nullptr;
    if (!src) return;
    // The dragged block, or all those chosen with it (in their order).
    const bool several = trigIsMarked(gTP.drag);
    const std::vector<int> taken = several ? std::vector<int>(gTP.marks.begin(), gTP.marks.end()) : std::vector<int>{gTP.drag.index};
    TrigListRef to = gTP.dropList;
    int at = gTP.dropIdx;
    const auto& from = gTP.drag;
    std::vector<TriggerCall>& fromList = *trigResolve(*t, from.list);
    if (taken.back() >= int(fromList.size())) return;
    std::vector<TriggerCall> moving;
    for (int i : taken) moving.push_back(fromList[size_t(i)]);
    // (the place, without the blocks that go away before it)
    const auto before = [&](int place) { return int(std::count_if(taken.begin(), taken.end(), [&](int i) { return i < place; })); };
    if (to == from.list) at -= before(at);
    const size_t depth = from.list.via.size();
    if (to.via.size() > depth && std::equal(from.list.via.begin(), from.list.via.end(), to.via.begin()) && to.via[depth].first == from.list.list)
        to.via[depth].second -= before(to.via[depth].second);
    for (size_t k = taken.size(); k-- > 0;) fromList.erase(fromList.begin() + taken[k]);
    trigInsertAll(*t, to, at, std::move(moving));
    trigChanged();
}

// A heavy trigger's fix (the pane's Apply link).
void trigApplyCostFix(const TriggerCostFix& fix) {
    TriggerNode* t = trigSelected();
    if (!t) return;
    const int before = TriggerSet::cost(*t);
    if (!TriggerSet::applyCostFix(*t, fix)) return;
    trigUnmark(), gTP.sel = {}, gTP.sel.index = -1;
    trigChanged();
    trigRefreshTree(gTE.sel);  // the tree's "heavy" mark
    setMessage(tr(L"The trigger costs about ") + std::to_wstring(TriggerSet::cost(*trigSelected())) + tr(L" actions each run (it was ") + std::to_wstring(before) +
               L"). Ctrl+Z undoes it.");
}

// The buttons on a category's or folder's page: add a trigger, one from a template, a folder or a variable there.
// `button` is the button's place on the pane (the picker opens under it).
void trigAddFromPane(int action, RECT button) {
    const std::vector<int> at = gTE.sel;
    if (!gTE.set.at(at)) return;
    if (at[0] == 0 && (action == 0 || action == 4 || action == 5)) return trigAddOwn(at, action == 4 ? TriggerNode::Own::Condition : action == 5 ? TriggerNode::Own::Value : TriggerNode::Own::Action);
    if (action == 0 || action == 2) return trigAdd(at, action == 2);
    std::vector<ListPickItem> items;
    if (action == 1) {
        for (size_t i = 0; i < trigTemplates().size(); ++i)
            if (trigTemplates()[i].category == at[0]) items.push_back({trigTemplates()[i].title, L"", std::to_string(i)});
    } else {
        items = trigVariableKindItems(false);
    }
    std::string pick;
    if (!trigPickFromPane(action == 1 ? tr(L"Templates") : tr(L"Kind"), items, {button.left, button.bottom + scale(4)}, pick) || pick.empty()) return;
    if (action == 1) trigAddTemplate(size_t(std::stoul(pick)));
    else trigAddVariable(at, pick);
}

// --- The pane's menu --------------------------------------------------------------------------------------------------
enum { kTrigPaneAddCond = 1, kTrigPaneAddAct, kTrigPaneUp, kTrigPaneDown, kTrigPaneToggle, kTrigPaneDelete, kTrigPaneFold, kTrigPaneCopy, kTrigPaneCut,
       kTrigPanePaste, kTrigPaneCode, kTrigPaneDuplicate, kTrigPaneDefinition, kTrigPaneInside = 100, kTrigPaneBlock = 1000 };

// The pane's right-button menu (the selected trigger; empty: none is selected). `blocks` gets the blocks of the Add
// submenus (item kTrigPaneBlock + index).
MenuModel trigPaneMenuModel(std::vector<const TriggerDef*>& blocks) {
    blocks.clear();
    TriggerNode* t = trigSelected();
    if (!t) return {};
    TriggerCall* sel = trigBlock(*t, gTP.sel);
    const TriggerDef* sd = sel ? TriggerDef::find(sel->def) : nullptr;
    MenuModel m;
    // Add a condition, Add an action: submenus of the picker's categories and their blocks (as the Add window lists
    // them), and Search... (the window). The block goes after the selected block of its kind, else at the end.
    auto addMenu = [&](bool cond) {
        MenuModel sub{menuItem(cond ? kTrigPaneAddCond : kTrigPaneAddAct, L"&Search\x2026"), menuSeparator()};
        constexpr int kPart = 15;  // the most blocks in one submenu: a menu taller than the screen cannot show all (it does not scroll)
        const std::vector<const TriggerDef*> listed = TriggerDef::listed();
        for (const std::string& cat : TriggerDef::listedCategories(cond ? 0 : 1)) {
            std::vector<const TriggerDef*> list;
            for (const TriggerDef* d : listed)
                if (d->listKind() == (cond ? 0 : 1) && d->category == cat) list.push_back(d);
            const int parts = (int(list.size()) + kPart - 1) / kPart;
            for (int part = 0; part < parts; ++part) {
                MenuModel cm;
                for (int k = part * kPart; k < std::min(int(list.size()), (part + 1) * kPart); ++k) {
                    std::wstring title = widen(list[size_t(k)]->title);
                    for (size_t q = title.find(L'&'); q != std::wstring::npos; q = title.find(L'&', q + 2)) title.insert(q, 1, L'&');
                    cm.push_back(menuItem(kTrigPaneBlock + int(blocks.size()), title));
                    blocks.push_back(list[size_t(k)]);
                }
                std::wstring name = widen(cat);
                if (parts > 1) name += L" (" + std::to_wstring(part + 1) + L" of " + std::to_wstring(parts) + L")";
                sub.push_back(menuPopup(name, std::move(cm)));
            }
        }
        m.push_back(menuPopup(cond ? L"Add &condition" : L"Add &action", std::move(sub)));
    };
    if (trigHasParts(t, gTP.sel.list)) {
        MenuModel parts;
        for (const TriggerDef* d : trigDrawParts()) parts.push_back(menuItem(kTrigPaneBlock + int(blocks.size()), widen(d->title))), blocks.push_back(d);
        m.push_back(menuPopup(L"&Add part", std::move(parts)));
    } else {
        addMenu(true);
        addMenu(false);
    }
    if (sd)
        for (size_t l = 0; l < sd->lists.size(); ++l) m.push_back(menuItem(kTrigPaneInside + int(l), tr(L"Add to ") + widen(sd->lists[l].title) + L"\x2026"));
    m.push_back(menuSeparator());
    if (sel) m.push_back(menuItem(kTrigPaneCut, L"Cu&t", L"Ctrl+X")), m.push_back(menuItem(kTrigPaneCopy, L"&Copy", L"Ctrl+C"));
    m.push_back(menuItem(kTrigPanePaste, L"&Paste", L"Ctrl+V", gTrigClip.blocks.empty()));
    if (sel) m.push_back(menuItem(kTrigPaneDuplicate, L"D&uplicate", L"Ctrl+D"));
    if (sel) {
        const int n = int(trigResolve(*t, gTP.sel.list)->size());
        m.push_back(menuSeparator());
        if (sd && !sd->lists.empty()) m.push_back(menuItem(kTrigPaneFold, sel->folded ? L"&Unfold" : L"&Fold"));
        m.push_back(menuItem(kTrigPaneToggle, sel->enabled ? L"Turn o&ff" : L"Turn &on"));
        m.push_back(menuItem(kTrigPaneUp, L"Move &up", L"Alt+Up", trigChosen(t).front() <= 0));
        m.push_back(menuItem(kTrigPaneDown, L"Move &down", L"Alt+Down", trigChosen(t).back() + 1 >= n));
        m.push_back(menuSeparator());
        m.push_back(menuItem(kTrigPaneDelete, L"De&lete", L"Del"));
    }
    m.push_back(menuSeparator());
    if (sd && (sd->own || (sel && effectNamed(trigEffectOf(*sel)).node))) m.push_back(menuItem(kTrigPaneDefinition, L"&Go to definition"));
    m.push_back(menuItem(kTrigPaneCode, L"Show &code"));
    return m;
}

// What the pane menu's item `pick` does (0: none was picked); `blocks` as trigPaneMenuModel made them.
void trigPaneMenuPick(int pick, const std::vector<const TriggerDef*>& blocks) {
    TriggerNode* t = trigSelected();
    if (!t) return;
    TriggerCall* sel = trigBlock(*t, gTP.sel);
    if (pick >= kTrigPaneBlock && pick < kTrigPaneBlock + int(blocks.size())) {  // a block from the Add submenus
        const TriggerDef& d = *blocks[size_t(pick - kTrigPaneBlock)];
        const auto [ref, at] = trigAddTarget(d.condition);
        trigAddTo(ref, at, d);
        return;
    }
    if (pick >= kTrigPaneInside && sel) return trigAddWithPicker(trigInside(gTP.sel, pick - kTrigPaneInside), -1);
    switch (pick) {
    case kTrigPaneAddCond:
    case kTrigPaneAddAct: {
        const bool cond = pick == kTrigPaneAddCond;
        const std::string id = trigPickBlock(cond, {}, trigHasParts(t, trigAddTarget(cond).first));
        if (id.empty()) return;
        const auto [ref, at] = trigAddTarget(cond);
        trigAddTo(ref, at, *TriggerDef::find(id));
        return;
    }
    case kTrigPaneUp: trigMoveLine(-1); return;
    case kTrigPaneDown: trigMoveLine(1); return;
    case kTrigPaneDelete: trigDeleteLine(); return;
    case kTrigPaneToggle:
        if (sel) {
            const bool on = !sel->enabled;
            std::vector<TriggerCall>& list = *trigResolve(*t, gTP.sel.list);
            for (int i : trigChosen(t)) list[size_t(i)].enabled = on;
            trigChanged();
        }
        return;
    case kTrigPaneFold:
        if (sel) sel->folded = !sel->folded, trigChanged();
        return;
    case kTrigPaneCopy:
    case kTrigPaneCut: trigFocusPane(), trigCopy(pick == kTrigPaneCut); return;
    case kTrigPanePaste: trigFocusPane(), trigPaste(); return;
    case kTrigPaneDuplicate: trigFocusPane(), trigDuplicate(); return;
    case kTrigPaneCode: showTriggerCode(); return;
    case kTrigPaneDefinition:
        if (sel) trigShowDefinition(*sel);
        return;
    }
}

// --- Copy, cut, paste and duplicate -----------------------------------------------------------------------------------
// With the pane focused: the selected block in the pane (with all it holds); else the tree's trigger, folder or
// variable. Pasted nodes get a unique name; pasted blocks go after the selected block when it is of the same kind,
// else at the end of the trigger's conditions or actions.

void trigCopy(bool cut) {
    TriggerNode* t = trigSelected();
    if (trigPaneFocused()) {
        TriggerCall* b = t ? trigBlock(*t, gTP.sel) : nullptr;
        if (!b) return;
        const std::vector<int> at = trigChosen(t);
        const std::vector<TriggerCall>& list = *trigResolve(*t, gTP.sel.list);
        gTrigClip.blocks.clear();
        for (int i : at) gTrigClip.blocks.push_back(list[size_t(i)]);
        TriggerSet::nameArgs(gTrigClip.blocks);
        gTrigClip.blockIsCondition = trigListIsCondition(*t, gTP.sel.list);
        const TriggerDef* d = TriggerDef::find(b->def);
        setMessage((cut ? tr(L"Cut ") : tr(L"Copied ")) + (at.size() > 1 ? std::to_wstring(at.size()) + tr(L" blocks") : widen(d ? d->title : b->def)));
        if (cut) trigDeleteLine();
        return;
    }
    TriggerNode* n = gTE.set.at(gTE.sel);
    if (!n || gTE.sel.size() < 2) return;
    const std::vector<std::vector<int>> all = !drawingOpen() && gTrigTree.chosenPaths().size() > 1 ? gTrigTree.chosenPaths() : std::vector<std::vector<int>>{gTE.sel};
    gTrigClip.nodes.clear();
    for (const auto& p : all) gTrigClip.nodes.push_back(*gTE.set.at(p)), TriggerSet::nameArgs(gTrigClip.nodes.back()), gTrigClip.nodes.back().variable.slot.clear();  // (a slot is of its project)
    setMessage((cut ? tr(L"Cut ") : tr(L"Copied ")) + (all.size() > 1 ? std::to_wstring(all.size()) + tr(L" items") : widen(n->shownName())));
    if (cut) {
        if (drawingOpen()) return effectDelete(std::string(n->name));
        gTE.set.removeAll(all);
        trigSave();
        trigRefreshTree(std::vector<int>(all[0].begin(), all[0].end() - 1));
    }
}

// Several nodes at `at` (as trigInsertNode takes it; behind: after it, also when it is a folder), one after the other with no gap:
// one undo step; they are chosen then.
void trigInsertNodes(std::vector<int> at, std::vector<TriggerNode> nodes, bool behind = false) {
    const bool lines = !nodes.empty() && nodes[0].isLine(), buttons = lines && nodes[0].isButton();
    std::erase_if(nodes, [&](const TriggerNode& n) { return n.isLine() != lines || n.isButton() != buttons; });
    if (lines && !trigLinesFit(at, nodes.size(), buttons)) return;
    if (!lines) at = trigOutOfMenu(std::move(at));
    std::vector<std::vector<int>> added;
    for (TriggerNode& node : nodes) {
        const TriggerNode* n = gTE.set.at(at);
        std::vector<int> parent = at;
        const bool after = (behind && !trigHolds(*n, node)) || !added.empty() || n->kind == TriggerNode::Kind::Trigger || (n->kind == TriggerNode::Kind::Variable && !trigHolds(*n, node));
        if (after) parent.pop_back();
        TriggerNode* p = gTE.set.at(parent);
        if (!lines) node.name = trigUniqueName(*p, node.name, node.kind == TriggerNode::Kind::Variable);
        const int index = buttons ? trigPlaceButton(*p, node) : after ? at.back() + 1 : int(p->children.size());
        p->children.insert(p->children.begin() + index, std::move(node));
        at = parent, at.push_back(index);
        trigOwnNamesUnique(at);
        if (buttons)  // (a button goes in its place: those after it moved)
            for (auto& was : added) was.back() += was.back() >= index;
        added.push_back(at);
    }
    trigSave();
    if (added.empty()) return;
    trigRefreshTree(added[0]);
    gTrigTree.choose(added);
}

// Ctrl+D: a copy of the selected block right below it (selected), or of the selected trigger, folder or
// variable in the tree. The clipboard is left alone.
void trigDuplicate() {
    TriggerNode* t = trigSelected();
    if (!trigTreeFocused() && t && trigBlock(*t, gTP.sel)) {
        std::vector<TriggerCall>& list = *trigResolve(*t, gTP.sel.list);
        const std::vector<int> at = trigChosen(t);
        std::vector<TriggerCall> copies;
        for (int i : at) copies.push_back(list[size_t(i)]);
        trigInsertAll(*t, TrigListRef(gTP.sel.list), at.back() + 1, std::move(copies));
        gTP.focus = {}, gTP.focus.ref.index = -1;
        trigChanged();
        setMessage(L"Duplicated");
        return;
    }
    TriggerNode* n = gTE.set.at(gTE.sel);
    if (!n || gTE.sel.size() < 2) return;
    if (const auto all = gTrigTree.chosenPaths(); all.size() > 1 && !drawingOpen()) {  // (the copies after the last of them)
        std::vector<TriggerNode> nodes;
        for (const auto& p : all) nodes.push_back(*gTE.set.at(p));
        return trigInsertNodes(all.back(), std::move(nodes), true);
    }
    TriggerNode node = *n;
    std::vector<int> parent(gTE.sel.begin(), gTE.sel.end() - 1);
    if (node.isLine() && !trigLinesFit(gTE.sel, 1, node.isButton())) return;
    if (!node.isLine()) node.name = trigUniqueName(*gTE.set.at(parent), node.name, node.kind == TriggerNode::Kind::Variable);
    const std::vector<int> path = trigInsertNode(gTE.sel, std::move(node));
    trigSave();
    trigRefreshTree(path);
}

void trigPaste() {
    if (trigPaneFocused() || (gTrigClip.nodes.empty() && !gTrigClip.blocks.empty())) {
        TriggerNode* t = trigSelected();
        if (!t || gTrigClip.blocks.empty()) return;
        const auto [ref, at] = trigAddTarget(gTrigClip.blockIsCondition);
        const bool parts = trigHasParts(t, ref);
        if (std::any_of(gTrigClip.blocks.begin(), gTrigClip.blocks.end(), [&](const TriggerCall& c) { return stardraft::drawBlock(c.def) != parts; }))
            return setMessage(parts ? L"This element can only have labels, icons, boxes and buttons" : L"The parts of an element can only be on the Elements tab");
        trigInsertAll(*t, ref, at, gTrigClip.blocks);
        trigChanged();
        setMessage(L"Pasted");
        return;
    }
    if (gTrigClip.nodes.empty() || !gTE.set.at(gTE.sel)) return;
    if (drawingOpen() && !std::all_of(gTrigClip.nodes.begin(), gTrigClip.nodes.end(), [](const TriggerNode& n) { return n.isDrawing(); })) return;  // (a trigger: not here)
    if (gTrigClip.nodes.size() > 1) {
        trigInsertNodes(gTE.sel, gTrigClip.nodes);
        return setMessage(tr(L"Pasted ") + std::to_wstring(gTrigClip.nodes.size()) + tr(L" items"));
    }
    TriggerNode node = gTrigClip.nodes[0];
    if (node.isLine() && !trigLinesFit(gTE.sel, 1, node.isButton())) return;
    std::vector<int> parent = trigOutOfMenu(gTE.sel);
    if (const TriggerNode* at = gTE.set.at(parent); at->kind == TriggerNode::Kind::Trigger || at->kind == TriggerNode::Kind::Variable) parent.pop_back();
    if (!node.isLine()) node.name = trigUniqueName(*gTE.set.at(parent), node.name, node.kind == TriggerNode::Kind::Variable);
    const std::vector<int> path = trigInsertNode(gTE.sel, std::move(node));
    trigSave();
    trigRefreshTree(path);
    setMessage(tr(L"Pasted ") + widen(gTE.set.at(path)->shownName()));
}

// --- The tree's commands (TrigTreeHost) -------------------------------------------------------------------------------
const TriggerNode* TrigTreeProgram::treeNode(const std::vector<int>& path) { return gTE.set.at(path); }

void trigTreeSelected(const std::vector<int>& path) {
    gTE.sel = path;
    gTE.scroll = 0;
    gTP.sel = {};
    trigUnmark();  // (the blocks chosen in another trigger)
    trigCodeRefresh();
    trigPaneRepaint();
    trigInfoRepaint();
}
void TrigTreeProgram::treeSelected(const std::vector<int>& path) { trigTreeSelected(path); }
void TrigTreeProgram::treeRename(const std::vector<int>& path, const std::string& name) { trigRenameNode(path, name); }
void TrigTreeProgram::treeDelete(const std::vector<int>&) { trigDelete(gTE.sel); }
// Drop: into a category or folder, or between triggers and variables (in their folder).
void TrigTreeProgram::treeMove(const std::vector<int>& from, const std::vector<int>& parent, int index) {
    const std::vector<int> moved = gTE.set.move(from, parent, index);
    if (from[0] != 0) trigOwnNamesUnique(moved);
    if (!moved.empty()) trigSave(), trigRefreshTree(moved);
}
void TrigTreeProgram::treeMoveAll(const std::vector<std::vector<int>>& from, const std::vector<int>& parent, int index) {
    const auto moved = gTE.set.moveAll(from, parent, index);
    for (const auto& p : moved) trigOwnNamesUnique(p);
    if (!moved.empty()) trigSave(), trigRefreshTree(moved[0]), gTrigTree.choose(moved);
}
void TrigTreeProgram::treeMenu(const std::vector<int>& path) { trigTreeMenuAt(path); }

// --- The values' blocks ---------------------------------------------------------------------------------------

// The block (or value block) whose value a hit is: from `top`, down through value `param` and the path but its last.
TriggerCall* trigValueOwner(TriggerCall* c, int param, const std::vector<int>& inner) {
    if (!c || inner.empty()) return c;
    std::vector<int> steps = {param};
    steps.insert(steps.end(), inner.begin(), inner.end() - 1);
    for (int st : steps) {
        if (st < 0 || st >= int(c->argBlocks.size()) || c->argBlocks[size_t(st)].empty()) return nullptr;
        c = &c->argBlocks[size_t(st)][0];
    }
    return c;
}
TriggerCall* gTrigEditOverride = nullptr;  // set: the pickers edit this value block (a chip's in the text pop-out)
TriggerCall* trigHitCall(const TrigParamHit& h) {
    if (gTrigEditOverride) return trigValueOwner(gTrigEditOverride, h.param, h.inner);
    TriggerNode* t = trigSelected();
    return trigValueOwner(t ? trigBlock(*t, h.ref) : nullptr, h.param, h.inner);
}
int trigHitParam(const TrigParamHit& h) { return h.inner.empty() ? h.param : h.inner.back(); }

// --- Selecting a value on the map (core/map_pick.inc, TRG-134) -----------------------------------------------------
// A one-unit value (or a unit variable's default value), a location value (or a per-player location's value) and a
// block's point (its x and y) can be selected by a click on the map. The pick goes to the Map workspace and comes back;
// the value is then set as one edit (one undo step, TRG-136).

struct TrigMapTarget {
    std::vector<int> node;   // the trigger or variable
    TrigBlockRef ref;
    int param = -1;          // the value; -1: a unit variable's default value; -10 - p: Player p + 1's value of a per-player variable, or a list's item p
    std::vector<int> inner;  // inside value blocks (see TrigParamHit)
    std::string def;         // the block when the pick started (another block there now: no change)
    bool variable() const { return param < 0; }
};

// A variable's default value by the target's `param`: its own (-1), Player p + 1's or a list's item p (-10 - p).
std::string trigDefaultValue(const TriggerVariable& v, int param) {
    if (param == -1) return v.initial;
    return param <= -10 && -10 - param < int(v.playerValues.size()) ? v.playerValues[size_t(-10 - param)] : "";
}

// The block of the target, as it is now (nullptr: it went, or another block is there).
TriggerCall* trigMapTargetCall(const TrigMapTarget& t) {
    TriggerNode* n = gTE.set.at(t.node);
    if (!n || (n->kind != TriggerNode::Kind::Trigger && !n->isDrawing())) return nullptr;
    TriggerCall* c = trigValueOwner(trigBlock(*n, t.ref), t.param, t.inner);
    return c && c->def == t.def ? c : nullptr;
}

// Back in the Triggers workspace: the target's values set (index and value), one undo step.
void trigSetMapValues(const TrigMapTarget& t, const std::vector<std::pair<int, std::string>>& values, const std::wstring& said) {
    trigRefreshTree(t.node);
    TriggerNode* n = gTE.set.at(t.node);
    bool changed = false;
    if (n && t.variable() && n->kind == TriggerNode::Kind::Variable) {
        for (const auto& [i, v] : values) {
            std::string* to = nullptr;
            if (i <= -10 && n->variable.kind == TriggerVariable::Kind::Array) {  // (an item that the list still has)
                if (-10 - i < triggerListSize(n->variable, trigVariables()) && trigDefaultValue(n->variable, i) != v) triggerSetItemValue(n->variable, -10 - i, v), changed = true;
                continue;
            }
            if (i == -1) to = &n->variable.initial;
            else if (i <= -10 && i > -18) n->variable.playerValues.resize(8), to = &n->variable.playerValues[size_t(-10 - i)];
            if (to && *to != v) *to = v, changed = true;
        }
    } else if (TriggerCall* c = trigMapTargetCall(t)) {
        for (const auto& [i, v] : values) {
            if (i >= 0 && i < int(c->args.size()) && c->args[size_t(i)] != v) c->args[size_t(i)] = v, changed = true;
            if (i >= 0 && i < int(c->argBlocks.size()) && !c->argBlocks[size_t(i)].empty()) c->argBlocks[size_t(i)].clear(), changed = true;  // (a value block there: the value takes its place)
        }
    } else {
        return setMessage(tr(L"Could not change the value. Its block no longer exists."));
    }
    if (changed) trigChanged();
    trigRefreshTree(t.node);
    setMessage(said);
}

// The card's title: the value and its block ("Location: Move a location to a point").
std::wstring trigMapPickTitle(const std::wstring& value, const TrigMapTarget& t) {
    std::wstring s = value;
    if (!s.empty()) s[0] = wchar_t(towupper(s[0]));
    const TriggerNode* n = gTE.set.at(t.node);
    if (n && t.variable()) return s + L": " + widen(n->name);
    if (const TriggerDef* d = TriggerDef::find(t.def)) return s + L": " + tr(widen(d->title));
    return s;
}

void trigStartUnitPick(TrigBlockRef ref, int param, std::vector<int> inner = {}) {
    TrigMapTarget t{gTE.sel, ref, param, std::move(inner), ""};
    MapPickRequest r;
    r.kind = MapPickKind::Unit;
    std::string now;
    if (TriggerNode* n = gTE.set.at(t.node); n && t.variable()) now = trigDefaultValue(n->variable, t.param);
    else if (n) {
        TriggerCall* c = trigValueOwner(trigBlock(*n, t.ref), t.param, t.inner);
        if (!c) return;
        t.def = c->def;
        const int at = t.inner.empty() ? t.param : t.inner.back();
        if (at >= 0 && at < int(c->args.size())) now = c->args[size_t(at)];
    }
    if (now.size() > 1 && now[0] == '@') r.hasSerial = true, r.currentSerial = uint32_t(std::strtoul(now.c_str() + 1, nullptr, 10));
    r.what = trigMapPickTitle(tr(L"One unit"), t);
    r.done = [t](const MapPickResult& m) {
        const std::string v = "@" + std::to_string(m.serial);
        trigSetMapValues(t, {{t.variable() ? t.param : t.inner.empty() ? t.param : t.inner.back(), v}}, tr(L"Selected ") + trigPickedUnitName(v));
    };
    mapPickStart(std::move(r));
}

// A location value of a block (param >= 0), or Player p + 1's location of a per-player variable or a list's item p (param -10 - p).
void trigStartLocationPick(TrigBlockRef ref, int param, std::vector<int> inner = {}) {
    TrigMapTarget t{gTE.sel, ref, param, std::move(inner), ""};
    MapPickRequest r;
    r.kind = MapPickKind::Location;
    std::string now;
    TriggerNode* n = gTE.set.at(t.node);
    if (!n) return;
    if (t.variable()) {
        now = trigDefaultValue(n->variable, t.param);
    } else {
        TriggerCall* c = trigValueOwner(trigBlock(*n, t.ref), t.param, t.inner);
        if (!c) return;
        t.def = c->def;
        const int at = t.inner.empty() ? t.param : t.inner.back();
        if (at >= 0 && at < int(c->args.size())) now = c->args[size_t(at)];
    }
    if (trigIsNumberText(now)) r.currentLocation = std::atoi(now.c_str()) - 1;
    r.what = trigMapPickTitle(tr(L"Location"), t);
    r.done = [t](const MapPickResult& m) {
        const Editor* ed = appState().ed.get();
        const std::wstring name = ed ? widen(ed->locationName(m.location)) : std::wstring();
        trigSetMapValues(t, {{t.variable() ? t.param : t.inner.empty() ? t.param : t.inner.back(), std::to_string(m.location + 1)}}, tr(L"Selected ") + name);
    };
    mapPickStart(std::move(r));
}

// A block's point (TRG-137): its x and y values (the block's pointX and pointY) in one pick.
void trigStartPointPick(TrigBlockRef ref, int param, std::vector<int> inner = {}) {
    TrigMapTarget t{gTE.sel, ref, param, std::move(inner), ""};
    TriggerNode* n = gTE.set.at(t.node);
    TriggerCall* c = n ? trigValueOwner(trigBlock(*n, t.ref), t.param, t.inner) : nullptr;
    const TriggerDef* d = c ? TriggerDef::find(c->def) : nullptr;
    if (!d || d->pointX < 0 || d->pointY < 0) return;
    t.def = c->def;
    MapPickRequest r;
    r.kind = MapPickKind::Point;
    const auto number = [&](int i) { return i < int(c->args.size()) && trigIsNumberText(c->args[size_t(i)]) ? std::atoi(c->args[size_t(i)].c_str()) : -1; };
    r.currentX = number(d->pointX), r.currentY = number(d->pointY);
    r.what = trigMapPickTitle(tr(L"Point"), t);
    const int px = d->pointX, py = d->pointY;
    r.done = [t, px, py](const MapPickResult& m) {
        trigSetMapValues(t, {{px, std::to_string(m.x)}, {py, std::to_string(m.y)}}, tr(L"Selected the point ") + widen(mapPointText(m.x, m.y)));
    };
    mapPickStart(std::move(r));
}

// A music track, a dot image or a picture (`type`: its parameter type) got a new name in the Assets workspace (core/media_model.inc): the blocks that name it
// by its old name get the new one. The triggers of the open project change (a step of the Triggers workspace), else
// its triggers.json.
void trigRenameMedia(const std::string& type, const std::string& from, const std::string& to) {
    EudProject* pr = activeProject();
    if (!pr) return;
    int changed = 0;
    std::function<void(std::vector<TriggerCall>&)> list;
    std::function<void(TriggerCall&)> call = [&](TriggerCall& c) {
        if (const TriggerDef* d = TriggerDef::find(c.def))
            for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i)
                if (d->params[i].type == type && c.args[i] == from) c.args[i] = to, ++changed;
        for (auto& l : c.lists) list(l);
        for (auto& l : c.argBlocks) list(l);
    };
    list = [&](std::vector<TriggerCall>& l) {
        for (TriggerCall& c : l) call(c);
    };
    std::function<void(TriggerNode&)> node = [&](TriggerNode& n) {
        list(n.conditions), list(n.actions);
        for (TriggerNode& k : n.children) node(k);
    };
    const auto place = [&](TriggerSet& set) {  // (the picture's place on the map)
        const auto at = type == "Picture" ? set.picturePlaces.extract(from) : decltype(set.picturePlaces.extract(from))();
        if (!at.empty()) set.picturePlaces[to] = at.mapped(), ++changed;
    };
    if (gTE.project == pr && !gTE.set.loadFailed) {
        for (TriggerNode& r : gTE.set.roots) node(r);
        place(gTE.set);
        if (changed) trigSave();
        return;
    }
    TriggerSet set;
    std::string err;
    if (!std::filesystem::exists(triggersFile(*pr)) || !set.load(triggersFile(*pr), err)) return;
    for (TriggerNode& r : set.roots) node(r);
    place(set);
    if (changed && !set.save(triggersFile(*pr), err)) shellLogError(trMessage(err));
}
