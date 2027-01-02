// The AI scripts workspace on this system: the core's view (core/views_ai_scripts.inc) fills the workspace area
// (registered with registerWorkspaceView in main_sdl.cpp). Edit's commands and Undo come here from the shell
// (core/commands_core.inc, sdl_history.inc). Included by main_sdl.cpp before sdl_triggers.inc.

#include "core/views_ai_scripts.inc"

AiScriptsView gSdlAiScripts;
void sdlShowHelp(const std::string& topic);  // (sdl_help.inc)
const bool gAiShowHelpSet = (gAiShowHelp = [](const std::string& topic) { sdlShowHelp(topic); }, true);
// (a snapshot with --popclick: the workspace's lists show in the picture, sdl_popshot.inc)
const bool gAiPickShotSet = [] {
    gAiPickShot = [](std::unique_ptr<ListPickView>& v, draw::Point at) {
        if (!gPopShot.wanted) return false;
        const draw::Point size = v->outerSize();
        popShotTake(std::move(v), at, size);
        return true;
    };
    return true;
}();

// (a test's Pick<n>: item n of the list)
const bool gAiPickTestSet = [] {
    gAiPickTest = [](const std::vector<ListPickItem>& items, std::string& out) {
        if (gMenuShotPick < 0) return false;
        const int n = std::exchange(gMenuShotPick, -2);
        out = n < int(items.size()) ? items[size_t(n)].value : "";
        if (!out.empty()) std::printf("list: picked %s\n", narrow(items[size_t(n)].label).c_str());
        return true;
    };
    return true;
}();

// The workspace shows: the active project's scripts are read again when the project changed.
void sdlAiScriptsShown() {
    aiRefresh();
    gSdlAiScripts.invalidate();
}
// What is wrong with the mod's scripts, for Start mod.
std::vector<std::string> aiModProblems() {
    aiRefresh();
    if (!gAi.mod) return {};
    if (!gAi.loadError.empty()) return {"Could not read .stardraft/aiscripts.json: " + gAi.loadError};
    std::vector<std::string> out;
    for (const std::string& p : gAi.proj.scripts.empty() ? std::vector<std::string>{} : gAi.problems) out.push_back("AI script " + p);
    std::vector<stardraft::aiscript::Doc> own;
    if (std::string why; !aiModOwnScripts(*gAi.mod, own, why)) out.push_back(why);
    for (std::string& p : modValuesProblems()) out.push_back(std::move(p));
    return out;
}
// The mod's plugins changed: the commands that the scripts can have.
void aiModPluginsChanged() {
    aiRefresh();
    if (!gAi.mod) return;
    gAi.proj.plugin = stardraft::mod_plugins::has(*gAi.mod, "aise") ? "aise" : "";
    aiCheck();
    std::error_code ec;
    if ((!gAi.proj.scripts.empty() || std::filesystem::exists(savedValuesFile(gAi.mod->folder()), ec)) && gAi.loadError.empty()) aiSave();  // (scripts that waited for the plugin go into the file)
    gSdlAiScripts.invalidate();
}
bool aiScriptsCommand(int id) { return gSdlAiScripts.command(id); }
void aiFindBlock() { gSdlAiScripts.findBlock(); }
bool aiScriptsCanUndo(bool redo) {
    aiRefresh();
    return aiCanUndo(redo);
}
std::wstring aiScriptsStepName(bool redo) { return aiStepName(redo); }
// Edit > Undo history: the steps, the newest first (as the other workspaces' lists).
UndoHistory aiScriptsHistory() {
    UndoHistory h;
    for (size_t i = gAi.at; i > 0 && h.done.size() < kHistoryShown; --i) h.done.push_back(gAi.steps[i].second);
    for (size_t i = gAi.at + 1; i < gAi.steps.size() && h.redo.size() < kHistoryShown; ++i) h.redo.push_back(gAi.steps[i].second);
    return h;
}

// --aiscripts demo[bad][many][:<block>] (bad: a jump to no label; many: 30 more scripts): the active project gets a script of each kind of block (saved in its aiscripts.json), and
// the workspace shows it with that block (of the script's top list) selected; for a snapshot.
void sdlAiScriptsDemo(const std::string& arg) {
    aiRefresh();
    using K = ai::Node::Kind;
    if (arg.rfind("demo", 0) == 0) {
        aiEdit(L"Demo", [&](ai::Project& p) {
            ai::Doc d;
            d.id = "S001", d.name = "Terran attack waves";
            d.body.push_back(ai::makeNode(K::StartTown));
            ai::Node b = ai::makeCommand(0x06);
            b.args = {2, 111, 80};  // 2 Barracks
            d.body.push_back(b);
            ai::Node iff = ai::makeNode(K::If);
            iff.args = {111};  // the AI has a Barracks
            ai::Node t = ai::makeCommand(0x4C);
            t.args = {12, 0};
            iff.lists[0].push_back(t);
            ai::Node w = ai::makeCommand(0x02);
            w.args = {120};
            iff.lists[1].push_back(w);
            d.body.push_back(iff);
            ai::Node every = ai::makeNode(K::Every);
            every.args = {stardraft::framesOfSeconds(90)};
            ai::Node att = ai::makeNode(K::Attack);
            ai::Node a1 = ai::makeCommand(0x0C), a2 = ai::makeCommand(0x0C);
            a1.args = {12, 0}, a2.args = {4, 34};
            att.lists[0] = {a1, a2};
            every.lists[0].push_back(att);
            ai::Node par = ai::makeNode(K::Parallel);
            par.lists[0].push_back(every);
            d.body.push_back(par);
            ai::Node lab = ai::makeNode(K::Label);
            lab.text = "defend";
            d.body.push_back(lab);
            ai::Node def = ai::makeCommand(0x13);
            def.args = {2, 0};
            d.body.push_back(def);
            ai::Node go = ai::makeCommand(0x00);
            ai::Node w2 = ai::makeCommand(0x02);
            w2.args = {stardraft::framesOfSeconds(30)};
            d.body.push_back(w2);
            go.labels = {arg.find("bad") != std::string::npos ? "nowhere" : "defend"};
            d.body.push_back(go);
            for (int k = 0; arg.find("many") != std::string::npos && k < 30; ++k) {  // (demomany: a list that is longer than the page)
                ai::Doc one = d;
                one.id = "M" + std::to_string(100 + k), one.name = (k % 3 ? "Zerg rush " : "Protoss defense ") + std::to_string(k + 1);
                p.scripts.push_back(std::move(one));
            }
            p.scripts.push_back(std::move(d));
        });
    }
    if (arg.rfind("order", 0) == 0) {  // order[:block]: a plain Terran build order (Build steps), then attack waves
        aiEdit(L"Demo", [&](ai::Project& p) {
            ai::Doc d;
            d.id = "S002", d.name = "Terran build order";
            d.body.push_back(ai::makeNode(K::StartTown));
            ai::Node order = ai::makeNode(K::BuildOrder);
            auto step = [&](uint32_t count, uint32_t unit, uint32_t prio) {
                ai::Node n = ai::makeNode(K::BuildStep);
                n.args = {count, unit, prio};
                order.lists[0].push_back(n);
            };
            const bool blood = arg.find("blood") != std::string::npos;  // (order-blood: Cosmonarchy's Bloodsummon)
            const uint32_t worker = blood ? 677 : 7, unit1 = blood ? 617 : 0, unit2 = blood ? 625 : 34;
            if (blood) d.name = "Bloodsummon build order";
            step(9, worker, 80);
            step(1, blood ? 618 : 109, 80);  // Grimoire, Supply Depot
            step(11, worker, 80);
            step(1, blood ? 681 : 111, 80);  // Skin Shed, Barracks
            step(1, blood ? 684 : 110, 80);  // Fomite, Refinery
            step(14, worker, 80);
            step(2, blood ? 681 : 111, 80);
            step(1, blood ? 685 : 112, 60);  // Cenotaph, Academy
            step(2, blood ? 666 : 109, 60);  // Atrium, Supply Depot
            d.body.push_back(order);
            ai::Node t1 = ai::makeCommand(0x4C), t2 = ai::makeCommand(0x4C);
            t1.args = {12, unit1}, t2.args = {4, unit2};
            d.body.push_back(t1), d.body.push_back(t2);
            ai::Node att = ai::makeNode(K::Attack);
            ai::Node a1 = ai::makeCommand(0x0C), a2 = ai::makeCommand(0x0C);
            a1.args = {12, unit1}, a2.args = {4, unit2};
            att.lists[0] = {a1, a2};
            d.body.push_back(att);
            p.scripts.push_back(std::move(d));
        });
    }
    if (arg.rfind("game:", 0) == 0 && gState.ed)  // game:<id>[:block]: a copy of that game script
        for (const ai::Entry& e : gAi.gameEntries)
            if (e.id == arg.substr(5, 4)) {
                ai::Script s;
                std::string err;
                if (ai::decodeGame(gState.ed->gameData(), e, s, err)) aiEdit(L"Copy a game script", [&](ai::Project& p) { p.scripts.push_back(ai::fromScript(s)); });
            }
    if (arg.rfind("open:", 0) == 0) {  // open:<id>[:block]: a script of the mod's files, as Open a script shows it
        std::string err;
        aiOpenModScript(arg.substr(5, 4), err);
        gSdlAiScripts.select(gAi.sel, arg.size() > 10 ? std::atoi(arg.c_str() + 10) : -1);
        return;
    }
    if (arg.rfind("aise", 0) == 0)  // aise[:block]: each command and condition of the aise plugin (a mod that has it)
        aiEdit(L"Demo", [&](ai::Project& p) {
            ai::Doc d;
            d.id = "S003", d.name = "Plugin commands";
            const std::vector<uint8_t> conditions = ai::conditions();
            for (const ai::CommandInfo& ci : ai::commands()) {
                if (!*ci.plugin) continue;
                const bool condition = std::find(conditions.begin(), conditions.end(), ci.op) != conditions.end();
                ai::Node n = condition ? ai::makeNode(K::If) : ai::makeCommand(ci.op);
                if (condition) n.op = ci.op, n.args = ai::makeCommand(ci.op).args, n.args.resize(ai::conditionParams(ci.op).size());
                if (!condition)
                    for (std::string& l : n.labels) l = ai::usesBlock(ci, n.args) ? "later" : "";
                d.body.push_back(std::move(n));
            }
            ai::Node later = ai::makeNode(K::Label);
            later.text = "later";
            d.body.push_back(later);
            p.scripts.push_back(std::move(d));
        });
    if (arg.rfind("idle", 0) == 0)  // idle[:block]: an idle order with conditions, and a wait at a map point
        aiEdit(L"Demo", [&](ai::Project& p) {
            ai::Doc d;
            d.id = "S004", d.name = "Idle order";
            ai::Node n = ai::makeCommand(0x75);
            n.args = {13, 50, 4, 9, 640, 229, 10, 16}, n.more.resize(8);
            n.more[7] = ai::idleBytes({{false, 0x0303, {50, 0, 0, 0}}, {false, 0x0800, {80, 0, 64, 1}}, {false, 0x0900, {0, 3, 0, 128, 0, 14}}, {true, 0x0331, {0, 75, 0, 0}}}, 0x20);
            d.body.push_back(std::move(n));
            for (const ai::CommandInfo& ci : ai::commands())
                for (size_t k = 0; k < ci.params.size() && d.body.size() < 2; ++k)
                    if (ci.params[k].type == ai::Param::Place) d.body.push_back(ai::makeCommand(ci.op)), d.body.back().args[k] = 512 | 1024 << 16;
            p.scripts.push_back(std::move(d));
        });
    if (arg == "issues") gSdlAiScripts.openIssues();  // (the project's scripts, with Check for issues open)
    const size_t c = arg.find(':', arg.rfind("game:", 0) == 0 ? 5 : 0);
    gSdlAiScripts.select(int(gAi.proj.scripts.size()) - 1, c == std::string::npos ? -1 : std::atoi(arg.c_str() + c + 1));
}
