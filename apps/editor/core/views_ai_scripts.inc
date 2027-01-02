// The AI scripts workspace (EUD projects; portable view, the SDL program shows it: sdl_ai_scripts.inc). An EUD map can
// have AI scripts of its own: Build writes them into one aiscript.bin (the game's scripts and the project's) that the
// map copies over the game's when it starts (src/project_build.cpp), and "Run AI script" in the triggers runs them.
//  Left: the project's scripts (New script, Copy a game script). Right: the selected script's name, its ID and its
//  settings, then its blocks as in the Triggers workspace: each block a sentence with its values as chips (a click picks
//  or types the value), blocks that hold blocks (If / Else, Repeat, In parallel, ...), the Add row under each list, the
//  grip to drag a block, and on/off, duplicate and delete on the row under the mouse. Under the blocks: what the
//  selected block does, the problems that stop a build, and the space left in the file.
// The model is stardraft::aiscript (include/stardraft/ai_blocks.h); the project keeps it in aiscripts.json, saved on
// every change, with Undo and Redo in the Edit menu.
// A Cosmonarchy BW map (modTab) with no project has AI scripts too: the map keeps them in its archive, the blocks in
// stardraft\aiscripts.json and the scripts in scripts\mapscript.bin, which the mod loads beside the game's files (its
// IDs may be the game's too) and its run_aiscript command (a trigger Comment) runs. Each change is a step of the map.
// A game mod (File > Mod) has them in its scripts\aiscript.bin (aiSaveMod), with the aise plugin's commands when it has it.

#include "stardraft/ai_blocks.h"
#include "stardraft/mod_plugins.h"

namespace ai = stardraft::aiscript;

// --- The model ----------------------------------------------------------------------------------------------------

struct AiScriptsState {
    ai::Project proj;
    const stardraft::EudProject* project = nullptr;  // the project the scripts are from
    const stardraft::GameMod* mod = nullptr;  // or the game mod (File > Mod): scripts\aiscript.bin, its blocks in .stardraft
    std::vector<std::string> dropped;  // (mod) the scripts of its file that have no room in the build
    std::string builtFile;  // (mod) scripts\aiscript.bin as StarDraft read or wrote it last
    const stardraft::Editor* map = nullptr;  // or the Cosmonarchy map (no project) that keeps them
    uint64_t mapMark = 0;  // (its openMark: another map at the same address is another map)
    uint64_t mapRevision = 0;  // (the map's after the last change here: the map's last undo step is that change)
    std::string mapSource;  // (the map's file as read or written: another one, as after a map undo, is read again)
    bool loaded = false;
    std::string loadError;  // aiscripts.json did not read: it is not saved over
    std::vector<std::pair<std::string, std::wstring>> steps;  // the file's text after each step, and the step's name
    size_t at = 0;
    std::string wheelOf;  // what the wheel changed last, in which step, and when (aiEdit)
    size_t wheelAt = 0;
    std::chrono::steady_clock::time_point wheelTime;
    int sel = 0;  // the script shown
    std::vector<std::string> problems;
    std::shared_ptr<ai::AdviseData> advise;  // (the game's unit names and gas costs, read once for each game data)
    uint64_t adviseOf = 0;
    size_t space = 0;
    stardraft::Bytes game;  // the game's aiscript.bin (a mod: the file that its scripts go into)
    std::vector<ai::Entry> gameEntries;
    stardraft::Bytes bw;  // (mod) its bwscript.bin, or the game's: only read
    std::vector<ai::Entry> modEntries;  // (mod) the scripts of these two files
    // (mod) a script of modEntries that is open and not changed yet: it shows after the project's scripts (sel is their count).
    // The first change puts it into the project, with its ID (aiEdit).
    std::optional<ai::Doc> viewed;
    int viewedRead = 0;  // another number for each one that was read
    std::vector<ai::Template> templates;  // Add a block's ready-made blocks (from the game's melee scripts)
};
inline AiScriptsState gAi;
inline bool aiViewing() { return gAi.viewed && gAi.sel == int(gAi.proj.scripts.size()); }
// The scripts that can be shown: the project's, then the one that is open from the mod's files.
inline int aiShownCount() { return int(gAi.proj.scripts.size()) + (gAi.viewed ? 1 : 0); }

inline std::filesystem::path aiFileOf(const stardraft::EudProject& p) { return p.folder() / "aiscripts.json"; }

// The game data that the scripts are read with (a mod's tab has no map).
inline const stardraft::GameData& aiGameData() { return shellState().ed ? shellState().ed->gameData() : shellState().data; }

// A game mod's files: the blocks, and the aiscript.bin that the mod had before StarDraft (the scripts go into it; none:
// the game's). Both are in a folder that Export leaves out.
inline std::filesystem::path aiModBlocks(const stardraft::GameMod& m) { return m.folder() / ".stardraft" / "aiscripts.json"; }
inline std::filesystem::path aiModBase(const stardraft::GameMod& m) { return m.folder() / ".stardraft" / "aiscript.bin"; }

// The game's aiscript.bin that the scripts go into (a Cosmonarchy map's: none, its file has its scripts only).
inline const stardraft::Bytes& aiBase() {
    static const stardraft::Bytes none;
    return gAi.map ? none : gAi.game;
}
// A Cosmonarchy map's file of its scripts: the blocks file, else its mapscript.bin ("j" or "b" and the bytes).
inline std::string aiMapSource(const stardraft::Editor& ed) {
    if (const stardraft::ArchiveFile* f = ed.archiveFile(ai::kMapScriptBlocksFile)) return "j" + std::string(f->data.begin(), f->data.end());
    if (const stardraft::ArchiveFile* f = ed.archiveFile(ai::kMapScriptFile)) return "b" + std::string(f->data.begin(), f->data.end());
    return {};
}

inline void aiCheck() {
    if (const AppState& app = shellState(); app.ed && gAi.project) gAi.proj.used = stardraft::gameAiScriptsRun(*gAi.project, *app.ed);
    gAi.problems = ai::checkProject(gAi.proj, aiBase());
    if (const stardraft::GameData& data = aiGameData(); (shellState().ed || gAi.mod) && (!gAi.advise || gAi.adviseOf != data.generation()))
        gAi.adviseOf = data.generation(), gAi.advise = std::make_shared<ai::AdviseData>(ai::adviseData(data));
    gAi.space = ai::projectSpaceLeft(gAi.proj, aiBase());
    gAi.dropped = gAi.mod ? ai::droppedScripts(gAi.proj, aiBase()) : std::vector<std::string>{};
}

// A project closes: its scripts are forgotten (a new project may get the same address).
inline void aiForgetProject(const stardraft::EudProject* pr) {
    if (gAi.project == pr) gAi = {};
}

inline void aiForgetMod(const stardraft::GameMod* mod) {
    if (mod && gAi.mod == mod) gAi = {};
}

inline void aiReadMap(const std::string& source);

// The file that a mod's scripts go into: the one that the mod had (kept beside the blocks from the first script on),
// else the game's.
inline void aiReadModBase(const stardraft::GameMod& mod) {
    namespace mp = stardraft::mod_plugins;
    std::error_code ec;
    std::string own, err;
    if (mp::readText(aiModBase(mod), own) || (!std::filesystem::exists(aiModBlocks(mod), ec) && mp::readText(mp::scriptFile(mod, "aiscript.bin"), own)))
        gAi.game.assign(own.begin(), own.end());
    else aiGameData().readFile("scripts\\aiscript.bin", gAi.game, err);
    // (its other files: the code of the scripts with none in aiscript.bin, and the names)
    if (mp::readText(mp::scriptFile(mod, "bwscript.bin"), own)) gAi.bw.assign(own.begin(), own.end());
    else if (!aiGameData().readFile("scripts\\bwscript.bin", gAi.bw, err)) gAi.bw.clear();
    stardraft::Bytes tbl;
    if (mp::readText(mod.folder() / "rez" / "stat_txt.tbl", own)) tbl.assign(own.begin(), own.end());
    else if (!aiGameData().readFile("rez\\stat_txt.tbl", tbl, err)) tbl.clear();
    gAi.modEntries = ai::readEntries(gAi.game, &gAi.bw);
    ai::nameEntries(gAi.modEntries, tbl);
}
// The scripts that Copy a script offers: a mod's, else the game's.
inline const std::vector<ai::Entry>& aiEntries() { return gAi.mod ? gAi.modEntries : gAi.gameEntries; }
inline bool aiDecodeEntry(const ai::Entry& e, ai::Script& s, std::string& err) {
    return gAi.mod ? ai::decode(e.bw ? gAi.bw : gAi.game, e, s, err) : ai::decodeGame(aiGameData(), e, s, err);
}
// Shows a script of the mod's files: the project's one with that ID, else the file's. False: it did not read.
inline bool aiOpenModScript(const std::string& id, std::string& err) {
    for (size_t i = 0; i < gAi.proj.scripts.size(); ++i)
        if (gAi.proj.scripts[i].id == id) return gAi.sel = int(i), true;
    for (const ai::Entry& e : gAi.modEntries) {
        if (e.id != id) continue;
        ai::Script s;
        if (!aiDecodeEntry(e, s, err)) return false;
        static int reads = 0;
        gAi.viewed = ai::fromScript(s), gAi.viewedRead = ++reads;
        gAi.sel = int(gAi.proj.scripts.size());
        return true;
    }
    err = "no script " + id;
    return false;
}

// The files of the mod's scripts changed: read again when they show.
void aiForget() { gAi.loaded = false; }

// The active project's scripts (read again when another project is active).
inline void aiRefresh() {
    const stardraft::EudProject* pr = activeProject();
    const AppState& st = shellState();
    const stardraft::GameMod* mod = activeGameMod();
    const stardraft::Editor* map = !pr && !mod && st.ed && modMapScripts() ? st.ed.get() : nullptr;
    const std::string source = map ? aiMapSource(*map) : std::string();
    const uint64_t mark = map ? map->openMark() : 0;
    if (gAi.loaded && pr == gAi.project && mod == gAi.mod && map == gAi.map && mark == gAi.mapMark && source == gAi.mapSource) return;
    if (gAi.loaded && map && map == gAi.map && mark == gAi.mapMark) {  // (the same map, its file changed (a map undo): the scripts again, the view stays)
        const int sel = gAi.sel;
        aiReadMap(source);
        gAi.sel = std::min(sel, std::max(0, int(gAi.proj.scripts.size()) - 1));
        return;
    }
    gAi = {};
    gAi.project = pr, gAi.mod = mod, gAi.map = map, gAi.mapMark = mark, gAi.loaded = true;
    if (const stardraft::GameData& data = aiGameData(); shellState().ed || mod) {
        std::string err;
        data.readFile("scripts\\aiscript.bin", gAi.game, err);
        gAi.gameEntries = ai::gameEntries(data);
        std::vector<ai::Script> melee;
        for (const char* id : {"TMCx", "ZMCx", "PMCx"})
            for (const ai::Entry& e : gAi.gameEntries)
                if (e.id == id) {
                    ai::Script s;
                    if (ai::decodeGame(data, e, s, err)) melee.push_back(std::move(s));
                }
        gAi.templates = ai::templates(melee);
    }
    if (pr && !gAi.proj.load(aiFileOf(*pr), gAi.loadError)) gAi.proj = {};
    if (map) return aiReadMap(source);
    if (mod) {
        gAi.proj.ownFile = true;
        if (stardraft::mod_plugins::has(*mod, "aise")) gAi.proj.plugin = "aise";
        // (the mod's own file: kept beside the blocks from the first script on, else as it is now)
        aiReadModBase(*mod);
        stardraft::mod_plugins::readText(stardraft::mod_plugins::scriptFile(*mod, "aiscript.bin"), gAi.builtFile);
        if (!gAi.proj.load(aiModBlocks(*mod), gAi.loadError)) gAi.proj.scripts.clear();
    }
    gAi.steps = {{gAi.proj.text(), L""}};
    aiCheck();
}

// A Cosmonarchy map's scripts from its file (aiMapSource): the blocks, else the scripts of its mapscript.bin.
inline void aiReadMap(const std::string& source) {
    gAi.proj = {}, gAi.loadError.clear(), gAi.mapSource = source;
    if (!source.empty() && source[0] == 'j' && !gAi.proj.fromText(source.substr(1), gAi.loadError)) gAi.proj = {};
    if (!source.empty() && source[0] == 'b') {
        std::string err;
        const stardraft::Bytes bin(source.begin() + 1, source.end());
        if (!ai::importMapScript(bin, gAi.proj, err)) gAi.proj = {}, gAi.loadError = "scripts\\mapscript.bin: " + err;
    }
    gAi.steps = {{gAi.proj.text(), L""}}, gAi.at = 0;
    aiCheck();
}

// A game mod's scripts: the blocks, then scripts\aiscript.bin made from them. With no script the mod has the file that it
// had before (or none). A script with a problem: the file stays as it was.
// StarDraft's own scripts of the mod go into the file with the project's: the one of the saved values (stardraft/campaign_values.h), with aise.
inline bool aiModOwnScripts(const stardraft::GameMod& mod, std::vector<ai::Doc>& out, std::string& err) {
    std::string text;
    stardraft::SavedValues v;
    stardraft::mod_plugins::readText(savedValuesFile(mod.folder()), text);
    if (!stardraft::mod_plugins::has(mod, "aise")) return true;
    if (!v.fromText(text, err)) return err = "Could not read .stardraft/values.json: " + err, false;
    ai::Doc d;
    if (stardraft::savedScript(v, d, err)) {
        if (std::any_of(gAi.proj.scripts.begin(), gAi.proj.scripts.end(), [&](const ai::Doc& s) { return s.id == d.id; })) return err = "The saved values use the AI script ID " + d.id, false;
        out.push_back(std::move(d));
    }
    return err.empty();
}
inline bool aiSaveMod(const stardraft::GameMod& mod, std::string& err) {
    namespace mp = stardraft::mod_plugins;
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path out = mp::scriptFile(mod, "aiscript.bin"), blocks = aiModBlocks(mod), base = aiModBase(mod);
    std::string own, changed;
    ai::Project all = gAi.proj;
    std::string ownErr;
    if (std::vector<ai::Doc> mine; aiModOwnScripts(mod, mine, ownErr)) all.scripts.insert(all.scripts.end(), mine.begin(), mine.end());
    else if (gAi.proj.scripts.empty() && !fs::exists(blocks, ec)) return err = ownErr, false;
    fs::create_directories(blocks.parent_path(), ec);
    if (!fs::exists(blocks, ec) && !all.scripts.empty()) {  // (the first script: what the mod had is kept)
        aiReadModBase(mod);  // (as it is now: another program can have written it)
        if (fs::exists(out, ec) && !fs::exists(base, ec) && (!mp::readText(out, own) || !mp::writeText(base, own, err))) return err = "Could not keep the mod aiscript.bin", false;
    } else if (fs::exists(out, ec)) {  // (another program wrote it since: a copy of that file stays)
        if (!mp::readText(out, own)) return err = "Could not read the mod aiscript.bin", false;
        if (own != gAi.builtFile) {
            fs::path copy;
            for (int k = 1; copy.empty() || fs::exists(copy, ec); ++k) copy = blocks.parent_path() / ("aiscript-changed-" + std::to_string(k) + ".bin");
            if (!mp::writeText(copy, own, err)) return false;
            changed = "Another program changed the mod aiscript.bin. That version is now .stardraft/" + copy.filename().string();
        }
    }
    if (all.scripts.empty() && ownErr.empty()) {
        if (!fs::exists(blocks, ec)) return true;
        if (fs::exists(base, ec)) {
            if (!mp::readText(base, own)) return err = "Could not read the mod aiscript.bin", false;
            if (!mp::writeText(out, own, err)) return false;
            gAi.builtFile = own;
            fs::remove(blocks, ec);
            if (!ec) fs::remove(base, ec);
        } else {
            fs::remove(out, ec);
            if (!ec) gAi.builtFile.clear(), fs::remove(blocks, ec);
        }
        return !ec || (err = "Could not remove the scripts: " + ec.message(), false);
    }
    if (!gAi.proj.save(blocks, err)) return err = "Could not save the scripts: " + err, false;
    if (!ownErr.empty()) return err = ownErr, false;  // (the blocks are kept; aiscript.bin stays as it was)
    stardraft::Bytes code;
    if (!ai::buildProject(all, gAi.game, code, err)) return err = "Could not save the mod aiscript.bin: " + err, false;
    fs::create_directories(out.parent_path(), ec);
    if (const std::string text(code.begin(), code.end()); mp::writeText(out, text, err)) gAi.builtFile = text;
    else return false;
    err = changed;
    return changed.empty();
}

// The Campaign page changed the saved values: the mod's file again, with their script.
bool aiValuesSave(const stardraft::GameMod& mod, std::string& err) {
    aiRefresh();
    if (gAi.mod != &mod) return err = "The mod is closed", false;
    if (!gAi.loadError.empty()) return err = "Could not read .stardraft/aiscripts.json: " + gAi.loadError, false;
    if (aiSaveMod(mod, err)) return true;
    if (!err.starts_with("Another program changed the mod aiscript.bin.")) return false;
    return shellErrorBox(trMessage(err), tr(L"AI scripts")), true;  // (the file is written, and a copy of the other one stays)
}
void aiValuesUsed(const stardraft::GameMod& mod, std::set<int>& units, std::set<std::string>& ids) {
    aiRefresh();
    if (gAi.mod != &mod) return;
    std::vector<ai::Script> all;
    std::string err;
    for (const ai::Entry& e : gAi.modEntries) {
        ids.insert(e.id);
        if (ai::Script s; e.offset && aiDecodeEntry(e, s, err)) all.push_back(std::move(s));
    }
    for (const ai::Doc& d : gAi.proj.scripts) {
        std::vector<std::string> problems;
        ids.insert(d.id);
        ai::Script s;
        ai::compile(d, s, problems), all.push_back(std::move(s));
    }
    stardraft::savedUnitsUsed(all, units);
}

// The scripts as they are now, kept: the project's aiscripts.json, or the Cosmonarchy map's files (one step of the map).
// `join`: the change is part of the last undo step (of a map: the map's own).
inline void aiSave(bool join = false) {
    std::string err;
    if (gAi.project) {
        if (!gAi.proj.save(aiFileOf(*gAi.project), err)) setMessage(tr(L"Could not save aiscripts.json: ") + trMessage(err));
        return;
    }
    if (gAi.mod) {
        if (!aiSaveMod(*gAi.mod, err)) setMessage(trMessage(err));
        return;
    }
    AppState& st = shellState();
    if (!gAi.map || st.ed.get() != gAi.map || st.ed->openMark() != gAi.mapMark) return;
    // (the archive's own name of a file, in any case: one file, not two)
    auto nameOf = [&](const char* n) {
        const stardraft::ArchiveFile* f = st.ed->archiveFile(n);
        return f ? f->name : std::string(n);
    };
    const std::string text = gAi.proj.text(), blocks = nameOf(ai::kMapScriptBlocksFile), bin = nameOf(ai::kMapScriptFile);
    if (gAi.proj.scripts.empty()) {
        st.ed->removeArchiveFiles({blocks, bin});
    } else {
        std::vector<stardraft::ArchiveFile> files{{blocks, stardraft::Bytes(text.begin(), text.end())}};
        stardraft::Bytes code;
        const bool built = ai::buildMapScript(gAi.proj, code, err);
        if (built) files.push_back({bin, std::move(code)});
        if (join) st.ed->amendLastStep(std::move(files));
        else st.ed->setArchiveFiles(std::move(files));
        if (!built && st.ed->archiveFile(bin)) {  // (a problem: no scripts that are not the blocks' in the map)
            st.ed->amendLastStep({}, {bin});
            setMessage(tr(L"The scripts have a problem, so the map has no scripts\\mapscript.bin until it is fixed: ") + trMessage(err));
        }
    }
    gAi.mapSource = aiMapSource(*st.ed), gAi.mapRevision = st.ed->revision();
}

// A change: `f` on the scripts, saved, one undo step named `name`.
// `wheel`: what a step of the wheel changes (a block's value); the steps that follow at once on the same are one undo step.
inline void aiEdit(const std::wstring& name, const std::function<void(ai::Project&)>& f, const std::string& wheel = {}) {
    if (!gAi.project && !gAi.map && !gAi.mod) return;
    if (!gAi.loadError.empty())
        return setMessage(gAi.map ? tr(L"Could not read the map's AI scripts, so StarDraft does not change them: ") + trMessage(gAi.loadError) + tr(L". Delete the file in Assets to start over.")
                                  : tr(L"Could not read aiscripts.json, so StarDraft does not change it: ") + trMessage(gAi.loadError));
    const bool viewing = aiViewing();  // (a script of the mod's file: this is its first change)
    if (viewing && gAi.mod) {
        const auto was = std::pair(gAi.game, gAi.bw);
        aiReadModBase(*gAi.mod);
        if (was != std::pair(gAi.game, gAi.bw)) {  // (what shows is of the file before)
            aiForget();
            return setMessage(tr(L"Another program changed the mod AI scripts. Open the script again."));
        }
    }
    std::string before;
    if (viewing) gAi.proj.scripts.push_back(*gAi.viewed), before = gAi.proj.text();
    f(gAi.proj);
    const std::string text = gAi.proj.text();
    if (viewing && text == before) return gAi.proj.scripts.pop_back();
    if (text == gAi.steps[gAi.at].first) return;
    if (viewing) gAi.viewed.reset();
    const auto time = std::chrono::steady_clock::now();
    const bool more = !viewing && !wheel.empty() && wheel == gAi.wheelOf && gAi.wheelAt == gAi.at && gAi.at > 0 && gAi.at + 1 == gAi.steps.size() && time - gAi.wheelTime < std::chrono::seconds(1) &&
                      (!gAi.map || gAi.map->revision() == gAi.mapRevision);
    if (more) gAi.steps[gAi.at].first = text;
    else {
        gAi.steps.resize(gAi.at + 1);
        gAi.steps.push_back({text, name});
        ++gAi.at;
    }
    gAi.wheelOf = wheel, gAi.wheelAt = gAi.at, gAi.wheelTime = time;
    aiSave(more);
    aiCheck();
}
inline bool aiCanUndo(bool redo) { return redo ? gAi.at + 1 < gAi.steps.size() : gAi.at > 0; }
inline std::wstring aiStepName(bool redo) {
    if (!aiCanUndo(redo)) return {};
    return redo ? gAi.steps[gAi.at + 1].second : gAi.steps[gAi.at].second;
}
// Undo (redo: Redo) `steps` steps; false when there is none.
inline bool aiUndo(bool redo, size_t steps) {
    size_t done = 0;
    const bool viewing = aiViewing();
    const std::string shown = !viewing && gAi.sel < int(gAi.proj.scripts.size()) ? gAi.proj.scripts[size_t(gAi.sel)].id : std::string();
    while (done < steps && aiCanUndo(redo)) gAi.at += redo ? 1 : size_t(-1), ++done;
    if (!done) return false;
    std::string err;
    gAi.proj.fromText(gAi.steps[gAi.at].first, err);
    aiSave();
    // (Redo of the first change of the script that shows: the project has it now)
    const int own = !gAi.viewed ? -1 : [&] {
        for (size_t i = 0; i < gAi.proj.scripts.size(); ++i)
            if (gAi.proj.scripts[i].id == gAi.viewed->id) return int(i);
        return -1;
    }();
    if (own >= 0) gAi.viewed.reset();
    if (viewing) gAi.sel = own >= 0 ? own : int(gAi.proj.scripts.size());
    else if (gAi.mod && !shown.empty() && std::none_of(gAi.proj.scripts.begin(), gAi.proj.scripts.end(), [&](const ai::Doc& d) { return d.id == shown; }))
        aiOpenModScript(shown, err);  // (the first change of a script of the mod's file, taken back: the file's script shows)
    if (gAi.sel >= aiShownCount()) gAi.sel = std::max(0, aiShownCount() - 1);
    aiCheck();
    return true;
}

// The project's scripts for "Run AI script" (name and ID).
std::vector<std::pair<std::string, std::string>> aiProjectScripts() {
    aiRefresh();
    std::vector<std::pair<std::string, std::string>> out;
    if (gAi.map) return out;  // (a Cosmonarchy map's scripts run with run_aiscript, not with Run AI script)
    for (const ai::Doc& d : gAi.proj.scripts) out.push_back({d.name, d.id});
    return out;
}

// Which game scripts the map keeps ("all" when the project has no scripts: no file, the game's own).
std::string aiProjectKeep() {
    aiRefresh();
    return gAi.proj.scripts.empty() ? "all" : ai::keepKey(gAi.proj.keep);
}

// --- Values -------------------------------------------------------------------------------------------------------

inline std::wstring aiUnitName(uint32_t v) {
    const std::wstring n = entryName("units", int(v));
    return n.empty() ? tr(L"unit #") + std::to_wstring(v) : n;
}
// A time in game frames, as seconds at Fastest speed (game_time.h).
inline std::wstring aiSecondsText(uint32_t frames) {
    if (stardraft::secondsOfFrames(frames) < 1) return std::to_wstring(frames) + tr(frames == 1 ? L" frame" : L" frames");  // (the game's "wait 1": one frame)
    wchar_t b[32];
    std::swprintf(b, 32, L"%g s", std::round(stardraft::secondsOfFrames(frames) * 10) / 10);
    return b;
}
// aise's groups of units.
inline constexpr std::pair<uint32_t, const wchar_t*> kAiUnitGroups[] = {{229, L"any unit"}, {230, L"men"}, {231, L"buildings"}, {232, L"factories"}};
// The options of idle_orders: its bits (aise src/idle_orders.rs). Bit 1 is the other way round: enemies are no target.
inline constexpr std::pair<uint32_t, const wchar_t*> kAiIdleFlags[] = {{1, L"at enemies"}, {2, L"at its own units"}, {4, L"at allies"}, {8, L"unseen ones too"}, {0x10, L"cloaked ones too"},
                                                                       {0x20, L"in combat"}, {0x40, L"when it dies"}, {0x4000, L"remove this idle order"}, {0x8000, L"remove this idle order or show an error"}};
inline std::wstring aiIdleOptions(uint32_t v) {
    const auto tr = [](const wchar_t* s) { return std::wstring(::tr(s)); };
    std::wstring s;
    for (const auto& [bit, words] : kAiIdleFlags)
        if (((v ^ 1) & bit) != 0) s += (s.empty() ? L"" : L", ") + tr(words);
    return s.empty() ? tr(L"at nothing") : s;
}
// The kinds of a condition that has all it says in its word, for the list and the chip.
struct AiIdleWord {
    uint16_t word, mask;
    const wchar_t *has, *not_;  // (not_: the word with the kind 2 in place of 1)
};
inline constexpr AiIdleWord kAiIdleEffects[] = {{0x0101, 0x40FF, L"has Ensnare", L"has no Ensnare"},
                                                {0x0102, 0x40FF, L"has Plague", L"has no Plague"},
                                                {0x0104, 0x40FF, L"has Lockdown", L"has no Lockdown"},
                                                {0x0108, 0x40FF, L"has Irradiate", L"has no Irradiate"},
                                                {0x0110, 0x40FF, L"has Parasite", L"has no Parasite"},
                                                {0x0120, 0x40FF, L"has Optical Flare", L"has no Optical Flare"},
                                                {0x0140, 0x40FF, L"has Defensive Matrix", L"has no Defensive Matrix"},
                                                {0x0180, 0x40FF, L"has Maelstrom", L"has no Maelstrom"},
                                                {0x4100, 0x40FF, L"has Stim Packs", L"has no Stim Packs"}};
inline constexpr std::pair<uint32_t, const wchar_t*> kAiIdleTargets[] = {{1, L"targets the other unit"}, {2, L"targets an enemy"}, {4, L"targets an ally"}, {8, L"targets its own unit"}, {0x10, L"targets nothing"}};
inline constexpr std::pair<uint32_t, const wchar_t*> kAiIdleGround[] = {{1, L"walkable"}, {2, L"buildable"}, {4, L"creep"}, {8, L"ramp"}};
inline constexpr const wchar_t* kAiIdleNumbers[] = {L"hit points", L"shields", L"hit points and shields", L"energy", L"units in the hangar", L"units on board"};
inline std::wstring aiIdleCondition(const ai::IdleCondition& c) {
    const auto tr = [](const wchar_t* s) { return std::wstring(::tr(s)); };
    const auto n16 = [&](size_t at) { return at + 2 <= c.data.size() ? uint32_t(c.data[at] | c.data[at + 1] << 8) : 0u; };
    const auto flags = [&](uint32_t v, const auto& names) {
        std::wstring s;
        for (const auto& [bit, words] : names)
            if (v & bit) s += (s.empty() ? L"" : L", ") + tr(words);
        return s;
    };
    const uint32_t low = c.word & 0xFF;
    switch (c.kind()) {
    case 1:
    case 2: {
        std::wstring s;
        for (const AiIdleWord& e : kAiIdleEffects)
            if (c.word & e.word & e.mask) s += (s.empty() ? L"" : L", ") + tr(c.kind() == 1 ? e.has : e.not_);
        return s.empty() ? tr(L"any effect") : s;
    }
    case 3: {
        const uint32_t v = n16(0) | n16(2) << 16;
        const bool percent = low & 2;
        // (aise compares the game's own numbers: hit points, shields and energy are in 256ths)
        wchar_t b[32];
        std::swprintf(b, 32, percent ? L"%.0f%%" : L"%.4g", !percent && low >> 4 < 4 ? int32_t(v) / 256.0 : double(int32_t(v)));
        return tr(kAiIdleNumbers[std::min<uint32_t>(low >> 4, 5)]) + L" " + tr(low & 1 ? L"above" : L"below") + L" " + b;
    }
    case 5: {
        const std::wstring n = entryName("orders", int(low));
        return tr(L"order") + L" " + (n.empty() ? L"#" + std::to_wstring(low) : n);
    }
    case 6: {
        wchar_t b[64];
        std::swprintf(b, 64, low ? ::tr(L"without the units.dat flags 0x%X") : ::tr(L"with the units.dat flags 0x%X"), unsigned(n16(0) | n16(2) << 16));
        return b;
    }
    case 7: return flags(low, kAiIdleTargets);
    case 8: return tr(L"every") + L" " + std::to_wstring(std::min(n16(0), n16(2))) + L"\x2013" + std::to_wstring(std::max(n16(0), n16(2))) + L" " + tr(L"frames");
    case 9: {
        std::wstring who;
        for (size_t k = 5; k < c.data.size(); ++k)
            for (const auto& [n, words] : ai::playerGroups())
                if (n == (c.data[k] & 0x7F)) who += (who.empty() ? L"" : L", ") + trigLabelText(words);
        const int mode = c.data.empty() ? 0 : c.data[0];
        return tr(mode == 1 ? L"at most" : mode == 10 ? L"exactly" : L"at least") + (L" " + std::to_wstring(n16(1))) + L" " + tr(L"units of") + L" " + who + L" " + tr(L"within") + L" " + std::to_wstring(n16(3)) + L" " +
               tr(L"pixels");
    }
    case 10: return tr(low ? L"not on ground that is" : L"on ground that is") + (L" " + flags(c.data.empty() ? 0u : c.data[0], kAiIdleGround));
    }
    return L"?";
}
// A value as its chip shows it. `more`: Node::more's part (a list of units, the conditions of idle_orders).
std::wstring trigLabelText(const std::string& label);  // (core/views_triggers_pane.inc)
// A block's sentence, group, title or description in the program's language. The values in it keep their names ("{unit}").
inline std::wstring aiText(const std::string& english) { return english.empty() ? std::wstring() : tr(widen(english)); }
// The place of the jump `p` among a command's jumps: its label is that one of Node::labels, also when a translated
// sentence has them in another order.
inline int aiJumpIndex(const std::vector<ai::ParamInfo>& params, int p) {
    return int(std::count_if(params.begin(), params.begin() + p, [](const ai::ParamInfo& i) { return i.type == ai::Param::Block; }));
}
inline std::wstring aiValueText(const ai::ParamInfo& p, uint32_t v, const stardraft::Bytes& more = {}) {
    switch (p.type) {
    case ai::Param::Unit:
    case ai::Param::Building:
    case ai::Param::Military: return aiUnitName(v);
    case ai::Param::Upgrade: {
        const std::wstring n = entryName("upgrades", int(v));
        return n.empty() ? tr(L"upgrade #") + std::to_wstring(v) : n;
    }
    case ai::Param::Tech: {
        const std::wstring n = entryName("techdata", int(v));
        return n.empty() ? tr(L"technology #") + std::to_wstring(v) : n;
    }
    case ai::Param::Order: {
        const std::wstring n = entryName("orders", int(v));
        return n.empty() ? tr(L"order #") + std::to_wstring(v) : n;
    }
    case ai::Param::Frames: return aiSecondsText(v);
    case ai::Param::Compare: return tr(v ? L"more than" : L"less than");
    case ai::Param::Then: return tr(v == 1 ? L"wait until done" : v == 2 ? L"continue" : L"wait until started");
    case ai::Param::Player: return tr(L"Player ") + std::to_wstring(v + 1);
    case ai::Param::Players: {
        std::wstring s;
        for (const auto& [n, words] : ai::playerGroups())
            if (v & 1u << n) s += (s.empty() ? L"" : L", ") + trigLabelText(words);
        return s;
    }
    case ai::Param::Units: {
        std::wstring s;
        const std::vector<uint32_t> units = ai::unitList(v, more);
        for (size_t k = 0; k < units.size(); ++k) {
            if (k == 4 && units.size() > 5) {  // (the rest: in the chip's tooltip)
                wchar_t b[64];
                std::swprintf(b, 64, tr(L" and %zu more"), units.size() - k);
                return s + b;
            }
            std::wstring one = aiUnitName(units[k]);
            for (const auto& [id, words] : kAiUnitGroups)
                if (units[k] == id) one = tr(words);
            s += (k ? L", " : L"") + one;
        }
        return s;
    }
    case ai::Param::IdleOptions: {
        const auto tr = [](const wchar_t* s) { return std::wstring(::tr(s)); };
        std::wstring s = aiIdleOptions(v);
        std::vector<ai::IdleCondition> conditions;
        uint32_t self = 0;
        if (!ai::idleConditions(more, conditions, self)) return s;
        for (const bool own : {false, true}) {
            std::wstring l = own && self & 0x20 ? tr(L"in combat") : L"";
            if (own && self & ~0x20u) l += (l.empty() ? L"" : L", ") + tr(L"options") + (L" " + std::to_wstring(self & ~0x20u));
            for (const ai::IdleCondition& c : conditions)
                if (c.self == own) l += (l.empty() ? L"" : L", ") + aiIdleCondition(c);
            if (!l.empty()) s += (own ? L"; " + tr(L"the unit itself") + L": " : L"; " + tr(L"target") + L": ") + l;
        }
        return s;
    }
    case ai::Param::Place:
        if (v == ai::kPlaceOfScript) return tr(L"script location");
        if ((v & 0xFFFF) == 0xFFFF) {
            const AppState& app = shellState();
            if (v >> 16 == 63) return tr(L"Anywhere");
            return app.ed && app.ed->locationUsed(int(v >> 16)) ? widen(app.ed->locationName(int(v >> 16))) : tr(L"location ") + std::to_wstring((v >> 16) + 1);
        }
        return L"(" + std::to_wstring(v & 0xFFFF) + L", " + std::to_wstring(v >> 16) + L")";
    case ai::Param::Choice:
    case ai::Param::Choice16:
        for (const auto& [n, words] : ai::choices(p))
            if (v == n) return trigLabelText(words);
        return std::to_wstring(v);
    default: return std::to_wstring(v);
    }
}

// Opens the help at a topic ("ai-script-blocks#build": sdl_help.inc's sdlShowHelp); nullptr: no help in this program.
inline void (*gAiShowHelp)(const std::string& topic) = nullptr;
// A test's hook: an item of the list in place of running it ("" and true: none).
inline bool (*gAiPickTest)(const std::vector<ListPickItem>&, std::string&) = nullptr;
// A snapshot's hook (the SDL program's sdl_popshot.inc): the list goes into the picture in place of running it. True
// when it went (then `v` is empty; else it stays).
inline bool (*gAiPickShot)(std::unique_ptr<ListPickView>& v, draw::Point) = nullptr;

// --- The view -----------------------------------------------------------------------------------------------------

class AiScriptsView final : public draw::View {
public:
    AiScriptsView() {
        search_.setPlaceholder(L"Search scripts");
        search_.onChange = [this] { sideAt_ = 0, invalidate(); };
        add(search_, {0, 0, 0, 0}), search_.setVisible(false);
    }
    bool focusable() const override { return true; }

    // Edit's commands (core/commands_core.inc: editInWorkspace).
    bool command(int id) {
        switch (id) {
        case ID_EDIT_DELETE: removeSelected(); return true;
        case ID_EDIT_DUPLICATE: duplicateSelected(); return true;
        case ID_EDIT_COPY: copySelected(false); return true;
        case ID_EDIT_CUT: copySelected(true); return true;
        case ID_EDIT_PASTE: paste(); return true;
        case ID_EDIT_SELECTALL: selectList(); return true;
        }
        return false;
    }

    void paint(draw::Canvas& c) override {
        aiRefresh();
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        if (!gAi.project && !gAi.map && !gAi.mod) {
            c.text({scale(24), scale(24), width(), scale(48)}, tr(L"AI scripts need an EUD project. Use File > Project > New EUD map."), kDim, draw::kLeft | draw::kMiddle);
            return;
        }
        if (gAi.sel >= aiShownCount()) gAi.sel = std::max(0, aiShownCount() - 1);
        paintSide(c);
        paintScript(c);
        if (next_.index >= 0) shellPost([this, n = std::exchange(next_, {})] {
            for (const Hit& h : hits_)
                if (h.param == n.param && h.index == n.index && h.list == n.list) {
                    const auto f = h.click;
                    return f();
                }
        });
    }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) {
            if (e.pt.x < sideW()) return sideAt_ -= int(e.wheel * float(scale(60))), invalidate(), true;
            if (codeW_ && e.pt.x >= width() - codeW_) {
                codeScroll_ = std::max(0, std::min(codeScroll_ - int(e.wheel * float(scale(60))), std::max(0, codeH_ - height())));
                return invalidate(), true;
            }
            if (const Hit* h = hitAt(e.pt); h && h->step && draw::wheelStep(e)) {  // (a value: draw::WheelGesture; a part of a notch waits)
                wheelAcc_ += e.wheel;
                const int n = int(wheelAcc_);
                wheelAcc_ -= float(n);
                const auto step = h->step;
                if (n) step(n);
                return invalidate(), true;
            }
            wheelAcc_ = 0;
            scroll_ = std::max(0, std::min(scroll_ - int(e.wheel * float(scale(60))), std::max(0, contentH_ - viewH_)));
            invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) {
            if (!hasFocus()) focus();
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
                if (it->menu && it->r.contains(e.pt)) {
                    const auto f = it->menu;
                    return f(e.pt), true;
                }
            return true;
        }
        if (e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if (e.kind == draw::MouseKind::Move) {
            if (drag_.move(*this, e.pt)) {
                dropAt(e.pt);
                edge_.at(*this, e.pt.y, 0, viewH_, [this, pt = e.pt](int by) {
                    if (!drag_.dragging()) return false;
                    dropAt(pt);
                    const int was = std::exchange(scroll_, std::clamp(scroll_ + by, 0, std::max(0, contentH_ - viewH_)));
                    return invalidate(), scroll_ != was;
                });
            }
            invalidate();
            return true;
        }
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (!hasFocus()) focus();
            const Hit* h = hitAt(e.pt);
            if (!h) return true;
            focus_ = -1, markPress_ = false;
            if (h->drag) {
                const Sel at{h->list, h->index};
                if (e.mods & (draw::kCtrl | draw::kShift)) return markClick(at, (e.mods & draw::kShift) != 0), true;
                markPress_ = chosen().size() > 1 && isOn(at);  // (one of several: a drag moves them all)
                if (markPress_) sel_.index = at.index, marksOf_ = sel_;
                else selectBlock(at);
                if (e.kind == draw::MouseKind::Down) drag_.press(*this, 0, e.pt);
                invalidate();
                return true;
            }
            if (h->chip) selectBlock({h->list, h->index});
            if (h->click) {
                auto f = h->click;
                f();
            }
            return true;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 0 && drag_.armed()) {
            const bool was = drag_.dragging(), in = drag_.release(*this, e.pt) >= 0;  // (released outside the page: no move)
            const Sel to = std::exchange(drop_, {});
            if (was && in && to.index >= 0) moveChosen(to.list, to.index);
            else if (!was && markPress_) marks_.clear();  // (a plain click on one of several: only that one)
            markPress_ = false;
            invalidate();
            return true;
        }
        return false;
    }
    void captureLost() override {
        if (drag_.armed()) drag_.cancel(*this), drop_ = {}, markPress_ = false, invalidate();
    }
    draw::Rect wheelTarget(draw::Point pt) override {
        const Hit* h = hitAt(pt);
        return h && h->step ? h->r : draw::Rect{};
    }
    int wheelScrolls(draw::Point) override { return contentH_ > viewH_; }

    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if ((e.mods & draw::kAlt) && (e.key == draw::Key::Up || e.key == draw::Key::Down)) return nudge(e.key == draw::Key::Up ? -1 : 1), true;
        if (e.mods & (draw::kCtrl | draw::kAlt | draw::kSuper)) return false;
        if (e.key == draw::Key::Delete) return removeSelected(), true;
        if (e.key == draw::Key::Up || e.key == draw::Key::Down) return step(e.key == draw::Key::Up ? -1 : 1, (e.mods & draw::kShift) != 0), true;
        if ((e.key == draw::Key::Enter || e.key == draw::Key::Tab) && sel_.index >= 0) return editValue(e.key == draw::Key::Enter ? 0 : e.mods & draw::kShift ? -1 : 1);
        if (e.key == draw::Key::Escape) return focus_ = -1, marks_.clear(), invalidate(), true;
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (drag_.dragging()) return draw::Cursor::SizeAll;
        const Hit* h = hitAt(pt);
        if (h && h->drag) return pt.x < h->r.left + scale(20) ? draw::Cursor::SizeAll : draw::Cursor::Arrow;
        return h && h->click ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        const Hit* h = hitAt(pt);
        return h ? h->tip : std::wstring();
    }

    // Ctrl+F: the script's labels and blocks in a list with a search. A pick selects the block, and the page scrolls to it (AIS-70).
    void findBlock() {
        const ai::Doc* d = doc();
        if (!d || d->body.empty()) return;
        std::vector<Sel> all;
        std::vector<ListPickItem> items, blocks;
        std::wstring label;
        std::string current;
        blocksOf(d->body, {}, [&](const ai::Node& n, const Sel& at) {
            const std::string value = std::to_string(all.size());
            all.push_back(at);
            if (at == sel_) current = value;
            if (n.kind == ai::Node::Kind::Label) return label = widen(n.text), items.push_back({label, L"Labels of the script", value});
            ListPickItem it{sentenceText(n), L"Blocks", value};
            it.detail = label;  // (the label that it is under)
            if (const ai::CommandInfo* ci = n.kind == ai::Node::Kind::Command ? ai::command(n.op) : nullptr) it.more = widen(ci->name);
            blocks.push_back(std::move(it));
        });
        items.insert(items.end(), std::make_move_iterator(blocks.begin()), std::make_move_iterator(blocks.end()));
        std::string picked;
        if (!pick(L"Find a block", std::move(items), current, find_, picked) || picked.empty()) return;
        selectBlock(all[size_t(std::atoi(picked.c_str()))]);
        showSel_ = true;
        focus(), invalidate();
    }

    // For a snapshot: the selected script and block (by index in its body).
    void openIssues() { issuesOpen_ = true, invalidate(); }  // (Check for issues, for a snapshot)
    void select(int script, int block) {
        gAi.sel = script;
        sel_ = {{}, block};
        invalidate();
    }
    // The state line of a snapshot (sdl_shot_state.inc).
    std::string state() const {
        aiRefresh();
        std::string s = "aiscripts=" + std::to_string(gAi.proj.scripts.size()) + " sel=" + std::to_string(gAi.sel) + " problems=" + std::to_string(gAi.problems.size()) +
                        " space=" + std::to_string(gAi.space) + " steps=" + std::to_string(gAi.at);
        if (search_.visible()) s += " found=" + std::to_string(found_) + " side=" + std::to_string(sideAt_);
        if (const ai::Doc* d = doc()) s += " id=" + d->id + " blocks=" + std::to_string(d->body.size()) + orderLine(*d);
        return s;
    }

private:
    // A list of blocks: (block index, list index) steps from the script's body; a block: its list and index.
    using ListPath = std::vector<int>;
    struct Sel {
        ListPath list;
        int index = -1;
        bool operator==(const Sel&) const = default;
    };
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        std::wstring tip;
        bool drag = false;  // a block's row: drags it (click: selects it)
        ListPath list;
        int index = -1;
        std::function<void(int)> step = nullptr;         // the wheel: that many notches up
        std::function<void(draw::Point)> menu = nullptr;  // the right button
        int param = -1;                                  // the block's value that it changes
        bool chip = false;                               // a value of the block's sentence (Tab and Enter open it)
    };
    struct Slot {  // a place a dragged block can go: before block `index` of `list`, at y
        ListPath list;
        int index;
        int y, x, w;
    };

    std::vector<Hit> hits_;
    SearchBox search_;  // (over a list of more than kFewScripts)
    static constexpr size_t kFewScripts = 8;
    int sideAt_ = 0, sideShown_ = -1, found_ = 0;  // the list's scroll, the script that it scrolled to, and how many the search finds
    std::vector<Slot> slots_;
    draw::Point mouse_{-1, -1};
    Sel sel_;
    std::set<int> marks_;      // several blocks chosen in the selected one's list (with it), while marksOf_ is the selected block
    Sel marksOf_;
    int anchor_ = -1;          // where a Shift+click range starts
    int focus_ = -1;           // the selected block's value that Tab is on
    kitui::ItemDrag drag_;     // the chosen blocks' drag (4 px before it starts, Esc ends it)
    blockrows::EdgeScroll edge_;
    Sel drop_;                 // where they go (index -1: nowhere)
    bool markPress_ = false;   // the press was on one of several chosen blocks
    int chipNo_ = 0;           // (the sentence that paints: the number of its next value)
    int scroll_ = 0, contentH_ = 0, viewH_ = 0;
    bool issuesOpen_ = false;  // (Check for issues)
    std::vector<int> rowH_;    // the height of each block's sentence, in the order of the rows; of the text and the place below
    size_t row_ = 0;
    std::set<std::string> labels_;  // (the script's, for its jumps)
    std::string rowsText_, rowsAbout_;
    int codeW_ = 0, codeScroll_ = 0, codeH_ = 0;  // the code pane: its width (0: hidden), scroll and content height
    struct CodeCache {
        std::string text;  // (the project's text that it was made from: aiscripts.json's)
        int sel = -1;
        const ai::Doc* doc = nullptr;
        ai::Script s;
        ai::CommandRanges ranges;
        std::vector<ai::ListingLine> lines;  // (pointers into s)
        std::vector<std::string> problems;
    } code_;
    int issuesPlayer_ = -1;    // (its player, 0 to 7; -1: the first computer player)
    std::vector<ai::Node> clip_;
    float wheelAcc_ = 0;
    draw::Rect find_;             // the Find a block button
    int advance_ = 0;             // the last list: Tab (1) or Shift+Tab (-1) ended it
    bool showSel_ = false;        // the next paint scrolls to the selected block
    struct Next {  // the value that opens after the next paint
        ListPath list;
        int index = -1, param = -1;
    } next_;

    static int sideW() { return scale(230); }
    const Hit* hitAt(draw::Point p) const {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(p)) return &*it;
        return nullptr;
    }
    bool hot(draw::Rect r) const { return r.contains(mouse_) && !drag_.dragging(); }
    void hit(draw::Rect r, std::function<void()> click, const std::wstring& tip = L"") { hits_.push_back({r, std::move(click), tip}); }

    static ai::Doc* doc() { return aiViewing() ? &*gAi.viewed : gAi.sel >= 0 && gAi.sel < int(gAi.proj.scripts.size()) ? &gAi.proj.scripts[size_t(gAi.sel)] : nullptr; }
    static std::vector<ai::Node>* listIn(ai::Doc& d, const ListPath& p) {
        std::vector<ai::Node>* l = &d.body;
        for (size_t k = 0; k + 1 < p.size(); k += 2) {
            if (p[k] < 0 || p[k] >= int(l->size())) return nullptr;
            ai::Node& n = (*l)[size_t(p[k])];
            if (p[k + 1] < 0 || p[k + 1] >= int(n.lists.size())) return nullptr;
            l = &n.lists[size_t(p[k + 1])];
        }
        return l;
    }
    static ai::Node* nodeIn(ai::Doc& d, const ListPath& p, int i) {
        std::vector<ai::Node>* l = listIn(d, p);
        return l && i >= 0 && i < int(l->size()) ? &(*l)[size_t(i)] : nullptr;
    }
    // An edit of the shown script's block (list, index): one undo step.
    void editNode(const ListPath& list, int index, const std::wstring& name, const std::function<void(ai::Node&)>& f, const std::string& wheel = {}) {
        const int s = gAi.sel;
        aiEdit(name, [&](ai::Project& p) {
            if (s < 0 || s >= int(p.scripts.size())) return;
            if (ai::Node* n = nodeIn(p.scripts[size_t(s)], list, index)) f(*n);
        }, wheel);
        invalidate();
    }
    void editList(const ListPath& list, const std::wstring& name, const std::function<void(std::vector<ai::Node>&)>& f) {
        const int s = gAi.sel;
        aiEdit(name, [&](ai::Project& p) {
            if (s < 0 || s >= int(p.scripts.size())) return;
            if (std::vector<ai::Node>* l = listIn(p.scripts[size_t(s)], list)) f(*l);
        });
        invalidate();
    }

    // --- Pickers ----------------------------------------------------------------------------------------------------
    bool pick(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, draw::Rect under, std::string& out) {
        advance_ = 0;
        if (gAiPickTest && gAiPickTest(items, out)) return !out.empty();
        auto v = std::make_unique<ListPickView>(title, std::move(items), current);
        if (!run(v, under)) return false;
        out = v->result();
        return true;
    }
    // A list with check boxes: `checked` as OK left it.
    bool pickMore(const std::wstring& title, std::vector<ListPickItem> items, std::set<std::string>& checked, draw::Rect under) {
        advance_ = 0;
        if (std::string one; gAiPickTest && gAiPickTest(items, one)) {
            if (one.empty()) return false;
            if (!checked.erase(one)) checked.insert(one);
            return true;
        }
        auto v = std::make_unique<ListPickView>(title, std::move(items), "");
        v->setMulti(checked, tr(L"OK"));
        if (!run(v, under)) return false;
        checked = v->checked();
        return true;
    }
    bool run(std::unique_ptr<ListPickView>& v, draw::Rect under) {
        const draw::Point o = origin(), at{o.x + under.left, o.y + under.bottom + scale(2)};
        if (gAiPickShot && gAiPickShot(v, at)) return false;
        const bool ok = runListPick(*v, at);
        advance_ = v->advance();
        return ok;
    }
    bool type(const std::wstring& title, const std::string& initial, draw::Rect field, std::string& out, const std::wstring& help = L"") {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = title, spec.initial = initial, spec.help = help;
        return shellEditValue(*this, field, spec, out);
    }
    // A number typed in a box, which says at once what is wrong. The same text: no change (a time between two shown ones stays).
    std::optional<long long> typeNumber(const std::wstring& title, const modset::Shown& shown, long long now, long long min, long long max, draw::Rect chip) {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = title + (*shown.unit ? L" (" + std::wstring(tr(shown.unit)) + L")" : L""), spec.initial = narrow(shown.text(now));
        const auto read = [shown](const std::string& t) { return shown.read(modset::trimmed(t)); };
        spec.problem = [=](const std::string& t) {
            const auto v = read(t);
            return !v ? std::wstring(tr(L"Type a number")) : *v < min || *v > max ? tr(L"Use value from ") + shown.text(min) + tr(L" to ") + shown.text(max) : std::wstring();
        };
        std::string text;
        if (!shellEditValue(*this, chip, spec, text) || modset::trimmed(text) == spec.initial) return std::nullopt;
        return read(text);
    }
    static std::vector<ListPickItem> datItems(const std::string& dat) {
        dataLoadForProject();
        return ::entryItems(dat);  // (a mod's new entries too)
    }
    static std::vector<ListPickItem> unitItems() {
        if (gAi.mod) return datItems("units");
        return unitRows();
    }
    // The table of a value that is an entry of the Data workspace ("": none).
    static std::string datOf(ai::Param t) {
        switch (t) {
        case ai::Param::Unit:
        case ai::Param::Building:
        case ai::Param::Military: return "units";
        case ai::Param::Upgrade: return "upgrades";
        case ai::Param::Tech: return "techdata";
        case ai::Param::Order: return "orders";
        default: return "";
        }
    }
    // The values that a value can be, for its list and the wheel (none: a number, or more than one at once).
    static std::vector<ListPickItem> valueItems(const ai::ParamInfo& pi, uint32_t now, bool* typed = nullptr) {
        std::vector<ListPickItem> items;
        const std::string dat = datOf(pi.type);
        if (dat == "units") return unitItems();
        if (!dat.empty()) return datItems(dat);
        switch (pi.type) {
        case ai::Param::Then: return {{L"wait until started", L"", "0"}, {L"wait until done", L"", "1"}, {L"continue", L"", "2"}};
        case ai::Param::Compare: return {{L"less than", L"", "0"}, {L"more than", L"", "1"}};
        case ai::Param::Player:
            for (int k = 0; k < 12; ++k) items.push_back(playerRow(k));
            return items;
        case ai::Param::Choice:
        case ai::Param::Choice16:
            for (const auto& [v, words] : ai::choices(pi, typed)) items.push_back({trigLabelText(words), L"", std::to_string(v)});
            return items;
        case ai::Param::Place: {
            items = {{L"script location", L"", std::to_string(ai::kPlaceOfScript)}, {L"Anywhere", L"", std::to_string(ai::placeOfLocation(63))}};
            const AppState& app = shellState();
            for (uint32_t k = 0; k < 255; ++k) {
                if (k == 63) continue;
                const bool here = app.ed && app.ed->locationUsed(int(k));
                if (app.ed && !here && now != ai::placeOfLocation(k)) continue;  // (an open map: its own locations)
                items.push_back(ofKind({here ? numberedLabel(int(k + 1), widen(app.ed->locationName(int(k)))) : tr(L"location ") + std::to_wstring(k + 1), L"Map locations", std::to_string(ai::placeOfLocation(k))}, "locations"));
            }
            return items;
        }
        default: return items;
        }
    }
    static uint32_t valueMax(const ai::ParamInfo& pi) {
        return pi.type == ai::Param::Dword ? 0xFFFFFFFFu : pi.type == ai::Param::Word || pi.type == ai::Param::Frames || pi.type == ai::Param::Choice16 ? 0xFFFFu : 0xFFu;
    }
    static bool isNumber(ai::Param t) {
        return datOf(t).empty() && t != ai::Param::Then && t != ai::Param::Compare && t != ai::Param::Player && t != ai::Param::Players && t != ai::Param::Units && t != ai::Param::IdleOptions && t != ai::Param::Place &&
               t != ai::Param::Text && t != ai::Param::Block && t != ai::Param::Choice && t != ai::Param::Choice16;
    }
    static std::string wheelKey(const ListPath& list, int index, int p) {
        std::string s = std::to_string(gAi.sel) + ":" + std::to_string(index) + ":" + std::to_string(p);
        for (const int k : list) s += "," + std::to_string(k);
        return s;
    }
    // The wheel on value `p` of a block: the number more or less, the item before or after in its list.
    void stepValue(const ListPath& list, int index, int p, int by) {
        ai::Doc* d = doc();
        const ai::Node* n = d ? nodeIn(*d, list, index) : nullptr;
        if (!n || p >= int(n->args.size())) return;
        const ai::ParamInfo pi = ai::nodeParams(*n)[size_t(p)];
        const uint32_t now = n->args[size_t(p)];
        long long v = now;
        if (isNumber(pi.type)) {
            v = std::clamp<long long>(v + by * (pi.type == ai::Param::Frames ? 24 : 1), 0, std::max(now, valueMax(pi)));
        } else {
            const std::vector<ListPickItem> all = valueItems(pi, now);
            int at = -1;
            for (size_t k = 0; k < all.size(); ++k)
                if (all[k].value == std::to_string(now)) at = int(k);
            if (at < 0) return;
            v = std::strtoll(all[size_t(std::clamp(at - by, 0, int(all.size()) - 1))].value.c_str(), nullptr, 10);
        }
        if (uint32_t(v) != now) editNode(list, index, tr(L"Set ") + trigLabelText(pi.name), [&](ai::Node& x) { x.args[size_t(p)] = uint32_t(v); }, wheelKey(list, index, p));
    }
    // The labels of the shown script, for a jump.
    static void labelsOf(const std::vector<ai::Node>& l, std::vector<std::string>& out) {
        for (const ai::Node& n : l) {
            if (n.kind == ai::Node::Kind::Label && std::find(out.begin(), out.end(), n.text) == out.end()) out.push_back(n.text);
            for (const auto& sub : n.lists) labelsOf(sub, out);
        }
    }
    // Sets value `p` of a block, with the bytes that follow it (Node::more).
    void setValue(const ListPath& list, int index, int p, const std::wstring& what, uint32_t v, stardraft::Bytes m = {}, const std::string& wheel = {}) {
        editNode(list, index, tr(L"Set ") + what, [&](ai::Node& x) {
            x.args[size_t(p)] = v;
            if (m.empty() && x.more.size() <= size_t(p)) return;
            x.more.resize(std::max(x.more.size(), size_t(p) + 1));
            x.more[size_t(p)] = std::move(m);
        }, wheel);
    }
    // A click on value `p` of a block: its list or its box. Tab in a list: the next value's opens.
    void editValue(const ListPath& list, int index, int p, draw::Rect chip) {
        advance_ = 0;
        changeValue(list, index, p, chip);
        ai::Doc* d = doc();
        const ai::Node* n = d ? nodeIn(*d, list, index) : nullptr;
        if (!advance_ || !n) return;
        const std::vector<ai::ParamInfo> params = ai::nodeParams(*n);
        int to = p + advance_;
        while (to >= 0 && to < int(params.size()) && (params[size_t(to)].type == ai::Param::Block || params[size_t(to)].type == ai::Param::Text)) to += advance_;
        if (to >= 0 && to < int(params.size())) next_ = {list, index, to}, invalidate();
    }
    void changeValue(const ListPath& list, int index, int p, draw::Rect chip) {
        ai::Doc* d = doc();
        ai::Node* n = d ? nodeIn(*d, list, index) : nullptr;
        if (!n) return;
        const std::vector<ai::ParamInfo> params = ai::nodeParams(*n);
        if (p < 0 || p >= int(params.size()) || p >= int(n->args.size())) return;
        const ai::ParamInfo pi = params[size_t(p)];
        const uint32_t now = n->args[size_t(p)];
        const std::wstring what = trigLabelText(pi.name);
        const stardraft::Bytes more = size_t(p) < n->more.size() ? n->more[size_t(p)] : stardraft::Bytes{};
        const auto set = [&](uint32_t v) { setValue(list, index, p, what, v); };
        const auto number = [&] {
            const bool time = pi.type == ai::Param::Frames;
            if (const auto v = typeNumber(what, time ? modset::secondsNumber(2) : modset::plainNumber(), now, 0, std::max(now, valueMax(pi)), chip)) set(uint32_t(*v));
        };
        std::string picked;
        switch (pi.type) {
        case ai::Param::Units: {
            std::vector<ListPickItem> items;
            for (const auto& [id, words] : kAiUnitGroups) items.push_back({words, L"Groups", std::to_string(id)});
            for (ListPickItem& u : unitItems())
                if (const int id = std::atoi(u.value.c_str()); id < 229 || id > 232) items.push_back(std::move(u));  // (these IDs are the groups)
            const std::vector<uint32_t> units = ai::unitList(now, more);
            std::set<std::string> on;
            for (const uint32_t u : units) on.insert(std::to_string(u));
            if (!pickMore(L"Search unit types", items, on, chip) || on.empty()) return;
            std::vector<uint32_t> out;  // (the ones that stay keep their places, the new ones come after)
            for (const uint32_t u : units)
                if (on.count(std::to_string(u))) out.push_back(u);
            for (const uint32_t u : units) on.erase(std::to_string(u));
            for (const ListPickItem& i : items)
                if (on.count(i.value)) out.push_back(uint32_t(std::atoi(i.value.c_str())));
            if (out == units || out.empty()) return;
            if (out.size() > 255) return setMessage(L"A unit list has at most 255 unit types");
            stardraft::Bytes m;
            const uint32_t v = ai::unitListValue(out, m);
            return setValue(list, index, p, what, v, std::move(m));
        }
        case ai::Param::Players: {
            std::vector<ListPickItem> items;
            std::set<std::string> on;
            uint32_t v = now;
            for (const auto& [id, words] : ai::playerGroups()) {
                items.push_back(playerOrGroupRow(words, trigLabelText(words), std::to_string(id)));
                if (now & 1u << id) on.insert(std::to_string(id));
                v &= ~(1u << id);
            }
            if (!pickMore(L"Players", std::move(items), on, chip) || on.empty()) return;
            for (const std::string& id : on) v |= 1u << std::atoi(id.c_str());
            return set(v);
        }
        case ai::Param::Place: {
            std::vector<ListPickItem> items = valueItems(pi, now);
            const bool point = isPoint(now);
            items.insert(items.begin() + 2, {L"Map point", L"", "p"});
            if (!pick(L"Place", std::move(items), point ? "p" : std::to_string(now), chip, picked)) return;
            if (picked != "p") return set(uint32_t(std::strtoul(picked.c_str(), nullptr, 10)));
            if (!point) set(0);  // (its numbers show beside it)
            return;
        }
        case ai::Param::IdleOptions: {
            std::vector<ListPickItem> items;
            std::set<std::string> on;
            for (const auto& [bit, words] : kAiIdleFlags) {
                items.push_back({tr(words), L"", std::to_string(bit)});
                if ((now ^ 1) & bit) on.insert(items.back().value);
            }
            std::vector<ai::IdleCondition> conditions;
            uint32_t self = 0;
            const bool readable = ai::idleConditions(more, conditions, self);
            if (readable) items.push_back({tr(L"the unit itself") + std::wstring(L": ") + tr(L"in combat"), L"", "s"});
            if (self & 0x20) on.insert("s");
            if (!pickMore(L"Options", std::move(items), on, chip)) return;
            uint32_t v = now;
            for (const auto& [bit, words] : kAiIdleFlags) v = on.count(std::to_string(bit)) ? (v | bit) : (v & ~bit);
            const uint32_t enemies = (v & 1) ^ 1;  // (its bit 1 is the other way round)
            v = (v & ~1u) | enemies;
            const uint32_t s = on.count("s") ? self | 0x20 : self & ~0x20u;
            return setValue(list, index, p, what, v, readable && s != self ? ai::idleBytes(conditions, s) : more);
        }
        case ai::Param::Choice:
        case ai::Param::Choice16: {
            bool typed = false;
            std::vector<ListPickItem> items = valueItems(pi, now, &typed);
            if (typed) items.push_back({L"Custom number\x2026", L"", "n"});
            if (!pick(what, std::move(items), std::to_string(now), chip, picked)) return;
            return picked == "n" ? number() : set(uint32_t(std::atoi(picked.c_str())));
        }
        default:
            if (isNumber(pi.type)) return number();
            const std::string dat = datOf(pi.type);
            if (pick(dat == "units" ? L"Search unit types" : dat == "upgrades" ? L"Search upgrades" : dat == "techdata" ? L"Search technologies" : dat == "orders" ? L"Search orders" : what, valueItems(pi, now), std::to_string(now), chip, picked))
                set(uint32_t(std::strtoul(picked.c_str(), nullptr, 10)));
        }
    }
    static bool isPoint(uint32_t place) { return place != ai::kPlaceOfScript && (place & 0xFFFF) != 0xFFFF; }

    // --- The conditions of idle_orders: chips after its options -------------------------------------------------------------
    static std::vector<ListPickItem> idleItems(bool own) {
        std::vector<ListPickItem> items;
        const auto add = [&](const std::wstring& words, uint32_t word, const wchar_t* section) { items.push_back({words, tr(section), std::to_string(word)}); };
        for (uint32_t k = 0; k < 6; ++k)
            for (uint32_t compare = 0; compare < (k < 4 ? 4u : 2u); ++compare)  // (2 and 3: a percent, not of the units inside)
                add(tr(kAiIdleNumbers[k]) + std::wstring(L" ") + tr(compare & 1 ? L"above" : L"below") + (compare & 2 ? L" %" : L""), 0x0300 | k << 4 | compare, L"Numbers");
        for (const AiIdleWord& e : kAiIdleEffects) add(tr(e.has), e.word, L"Effects"), add(tr(e.not_), (e.word & ~0x0100u) | 0x0200u, L"Effects");
        for (const auto& [bit, words] : kAiIdleTargets) add(tr(words), 0x0700 | bit, L"Targets");
        for (const auto& [bit, words] : kAiIdleGround)
            add(tr(L"on ground that is") + (L" " + std::wstring(tr(words))), 0x10A00 | bit << 20, L"Ground"), add(tr(L"not on ground that is") + (L" " + std::wstring(tr(words))), 0x10A01 | bit << 20, L"Ground");
        add(tr(L"order") + std::wstring(L"\x2026"), 0x0500, L"Other");
        add(tr(L"units around it"), 0x0900, L"Other");
        if (!own) add(tr(L"Random rate"), 0x0800, L"Other");
        return items;
    }
    // A new condition from a list, with the first values of its kind (its chips change them).
    bool pickIdle(bool own, const std::string& now, draw::Rect chip, ai::IdleCondition& c) {
        std::string picked;
        if (!pick(L"Condition", idleItems(own), now, chip, picked) || picked.empty() || picked == now) return false;
        const uint32_t n = uint32_t(std::strtoul(picked.c_str(), nullptr, 10));
        c = {}, c.self = own, c.word = uint16_t(n);
        const auto put = [&](uint32_t x, int bytes) {
            for (int k = 0; k < bytes; ++k) c.data.push_back(uint8_t(x >> (8 * k)));
        };
        switch (c.kind()) {
        case 3: put(n & 2 ? 50 : (n >> 4 & 0xF) < 4 ? 256 : 1, 4); break;
        case 5:
            if (!pick(L"Search orders", datItems("orders"), "", chip, picked) || picked.empty()) return false;
            c.word = uint16_t(0x0500 | (std::atoi(picked.c_str()) & 0xFF));
            break;
        case 8: put(80, 2), put(320, 2); break;
        case 9: put(0, 1), put(3, 2), put(128, 2), put(14, 1); break;
        case 10: put(n >> 20, 1); break;
        }
        return true;
    }
    static void addIdle(std::vector<ai::IdleCondition>& conditions, ai::IdleCondition c) {
        // (aise keeps the last one of these kinds: a new one takes the place of the old one)
        const int kind = c.kind();
        if (kind == 5 || kind == 8 || kind == 9)
            std::erase_if(conditions, [&](const ai::IdleCondition& o) { return o.kind() == kind && (o.self == c.self || kind == 8); });
        const auto same = std::find_if(conditions.begin(), conditions.end(), [&](const ai::IdleCondition& o) { return o.kind() == kind && o.self == c.self && (kind != 10 || (o.word & 0xFF) == (c.word & 0xFF)); });
        if (same != conditions.end() && kind != 3 && kind != 10) same->word |= c.word;  // (effects and targets: bits of one word)
        else if (same != conditions.end() && kind == 10 && !same->data.empty()) same->data[0] |= c.data[0];
        else conditions.push_back(std::move(c));
    }
    // Changes the conditions of value `p`.
    void editIdle(const ListPath& list, int index, int p, const std::function<void(std::vector<ai::IdleCondition>&)>& f, const std::string& wheel = {}) {
        ai::Doc* d = doc();
        const ai::Node* n = d ? nodeIn(*d, list, index) : nullptr;
        if (!n || p >= int(n->args.size())) return;
        std::vector<ai::IdleCondition> conditions;
        uint32_t self = 0;
        if (!ai::idleConditions(size_t(p) < n->more.size() ? n->more[size_t(p)] : stardraft::Bytes{}, conditions, self)) return setMessage(L"StarDraft cannot read these conditions");
        f(conditions);
        setValue(list, index, p, tr(L"Condition"), n->args[size_t(p)], ai::idleBytes(conditions, self), wheel.empty() ? "" : wheelKey(list, index, p) + wheel);
    }
    // Draws a value of a block's sentence (sentence()): its text, and what a click, the wheel, the right button and the × do.
    struct ChipDo {
        std::function<void(draw::Rect)> click;
        std::function<void(int)> step = nullptr;
        std::function<void(draw::Point)> menu = nullptr;
        std::function<void()> remove = nullptr;
        int param = -1;
    };
    using PutChip = std::function<void(const std::wstring&, const std::wstring&, ChipDo)>;
    using PutWord = std::function<void(const std::wstring&)>;
    // A number of `size` bytes in a condition's data.
    void idleNumber(const PutChip& chip, const ListPath& list, int index, int p, size_t at, const ai::IdleCondition& c, size_t from, int size, const modset::Shown& shown, long long max, const std::wstring& title) {
        long long now = 0;
        for (int k = 0; k < size && from + size_t(k) < c.data.size(); ++k) now |= (long long)(c.data[from + size_t(k)]) << (8 * k);
        if (size == 4) now = int32_t(uint32_t(now));
        const auto set = [this, list, index, p, at, from, size](long long v, const std::string& wheel) {
            editIdle(list, index, p, [&](std::vector<ai::IdleCondition>& all) {
                if (at >= all.size() || all[at].data.size() < from + size_t(size)) return;
                for (int k = 0; k < size; ++k) all[at].data[from + size_t(k)] = uint8_t(uint32_t(v) >> (8 * k));
            }, wheel);
        };
        const long long low = std::min(0LL, now), high = std::max(max, now);
        const std::string key = "." + std::to_string(at) + "." + std::to_string(from);
        chip(shown.text(now) + (*shown.unit ? (std::wstring(shown.unit) == L"%" ? L"" : L" ") + std::wstring(tr(shown.unit)) : L""), title,
             {[this, set, title, shown, now, low, high](draw::Rect r) {
                  if (const auto v = typeNumber(title, shown, now, low, high, r)) set(*v, "");
              },
              [set, now, shown, low, high, key](int by) {
                  if (const long long v = std::clamp(now + by * shown.by, low, high); v != now) set(v, key);
              }});
    }
    void idleChips(const PutWord& word, const PutChip& chip, const ListPath& list, int index, int p, const std::vector<ai::IdleCondition>& conditions, uint32_t self) {
        const auto n16 = [](const ai::IdleCondition& c, size_t at) { return at + 2 <= c.data.size() ? uint32_t(c.data[at] | c.data[at + 1] << 8) : 0u; };
        for (const bool own : {false, true}) {
            word(own ? tr(L"the unit itself") : tr(L"target"));
            if (own && self & 0x20) word(tr(L"in combat"));
            if (own && self & ~0x20u) word(tr(L"options") + (L" " + std::to_wstring(self & ~0x20u)));
            for (size_t at = 0; at < conditions.size(); ++at) {
                const ai::IdleCondition& c = conditions[at];
                if (c.self != own) continue;
                const uint32_t low = c.word & 0xFF;
                const int kind = c.kind();
                // (its item in the list: the bits of the ground are beside the word)
                const std::string now = std::to_string(kind == 10 && !c.data.empty() ? 0x10000u | c.word | uint32_t(c.data[0]) << 20 : kind == 5 ? 0x0500u : kind == 9 ? 0x0900u : uint32_t(c.word));
                ChipDo act;
                act.click = [this, list, index, p, at, own, now, kind](draw::Rect r) {
                    ai::IdleCondition fresh;
                    if (!pickIdle(own, kind == 5 ? "" : now, r, fresh)) return;
                    editIdle(list, index, p, [&](std::vector<ai::IdleCondition>& all) {
                        if (at < all.size()) all.erase(all.begin() + std::ptrdiff_t(at));
                        addIdle(all, fresh);
                    });
                };
                act.remove = [this, list, index, p, at] {
                    editIdle(list, index, p, [&](std::vector<ai::IdleCondition>& all) {
                        if (at < all.size()) all.erase(all.begin() + std::ptrdiff_t(at));
                    });
                };
                if (kind == 5) act.menu = [this, low](draw::Point pt) { entryMenu(pt, "orders", int(low)); };
                const auto number = [&](size_t from, int size, const modset::Shown& shown, long long max, const wchar_t* title) { idleNumber(chip, list, index, p, at, c, from, size, shown, max, tr(title)); };
                if (kind == 3 && c.data.size() >= 4) {
                    const uint32_t what = std::min<uint32_t>(low >> 4, 5);
                    chip(tr(kAiIdleNumbers[what]) + std::wstring(L" ") + tr(low & 1 ? L"above" : L"below"), tr(L"Condition"), std::move(act));
                    if (low & 2) number(0, 4, modset::percentNumber(), 100, L"Percent");
                    else number(0, 4, what < 4 ? modset::pointsNumber() : modset::plainNumber(), 0x7FFFFFFF, L"Number");
                } else if (kind == 8 && c.data.size() >= 4) {
                    chip(tr(L"every"), tr(L"Condition"), std::move(act));
                    const size_t first = n16(c, 0) <= n16(c, 2) ? 0 : 2;  // (the smaller one first, wherever it is)
                    number(first, 2, modset::secondsNumber(2), 0xFFFF, L"Shortest time");
                    word(L"\x2013");
                    number(2 - first, 2, modset::secondsNumber(2), 0xFFFF, L"Longest time");
                } else if (kind == 9 && c.data.size() >= 6) {
                    const int mode = c.data[0];
                    chip(tr(mode == 1 ? L"at most" : mode == 10 ? L"exactly" : L"at least"), tr(L"Condition"), std::move(act));
                    number(1, 2, modset::plainNumber(), 0xFFFF, L"Units");
                    word(tr(L"units of"));
                    std::wstring who;
                    std::set<std::string> on;
                    for (size_t k = 5; k < c.data.size(); ++k)
                        for (const auto& [n, words] : ai::playerGroups())
                            if (n == (c.data[k] & 0x7F)) who += (who.empty() ? L"" : L", ") + std::wstring(trigLabelText(words)), on.insert(std::to_string(n));
                    chip(who.empty() ? L"?" : who, tr(L"Players"), {[this, list, index, p, at, on](draw::Rect r) {
                        std::vector<ListPickItem> items;
                        for (const auto& [id, words] : ai::playerGroups()) items.push_back({trigLabelText(words), L"", std::to_string(id)});
                        std::set<std::string> now = on;
                        if (!pickMore(L"Players", items, now, r) || now.empty() || now == on) return;
                        editIdle(list, index, p, [&](std::vector<ai::IdleCondition>& all) {
                            if (at >= all.size() || all[at].data.size() < 6) return;
                            all[at].data.resize(5);
                            for (const ListPickItem& i : items)
                                if (now.count(i.value)) all[at].data.push_back(uint8_t(std::atoi(i.value.c_str()) | 0x80));  // (0x80: one more follows)
                            all[at].data.back() &= 0x7F;
                        });
                    }});
                    word(tr(L"within"));
                    modset::Shown px;
                    px.unit = L"px", px.by = 32;
                    number(3, 2, px, 0x7FFF, L"Distance");
                } else {
                    chip(aiIdleCondition(c), tr(L"Condition"), std::move(act));
                }
            }
            chip(L"+", tr(L"Add condition"), {[this, list, index, p, own](draw::Rect r) {
                ai::IdleCondition fresh;
                if (pickIdle(own, "", r, fresh)) editIdle(list, index, p, [&](std::vector<ai::IdleCondition>& all) { addIdle(all, fresh); });
            }});
        }
    }

    // --- The menus of the right button ----------------------------------------------------------------------------------------
    void entryMenu(draw::Point at, const std::string& dat, int id) {
        const auto open = [dat, id] {
            dataLoadForProject();
            dataGoTo(dat, id);
        };
        shellPopupMenuAt(*this, at, {blockrows::menuItem(tr(L"Open in Data"), UiIcon::OpenExternal, open)}, entryName(dat, id), {});
    }
    void blockMenu(const ListPath& list, int index, draw::Point at) {
        ai::Doc* d = doc();
        const ai::Node* n = d ? nodeIn(*d, list, index) : nullptr;
        if (!n) return;
        if (!isOn({list, index})) selectBlock({list, index});
        else sel_.index = index, marksOf_ = sel_;  // (the menu acts on all of them)
        invalidate();
        const std::vector<int> at0 = chosen();
        blockrows::MenuDo m;
        m.cut = [this] { copySelected(true); }, m.copy = [this] { copySelected(false); }, m.duplicate = [this] { duplicateSelected(); }, m.remove = [this] { removeSelected(); };
        if (!clip_.empty()) m.paste = [this] { paste(); };
        m.off = !n->enabled, m.toggle = [this] { toggleChosen(); };
        if (at0.front() > 0) m.up = [this] { nudge(-1); };
        if (at0.back() + 1 < int(listIn(*d, list)->size())) m.down = [this] { nudge(1); };
        std::vector<stardraft::kit::MenuItem> items;
        blockrows::addMenu(items, std::move(m));
        shellPopupMenuAt(*this, at, std::move(items), ai::nodeParams(*n).empty() ? aiText(ai::kindInfo(n->kind).title) : tr(L"Block"), {});
    }
    void scriptMenu(int i, draw::Point at) {
        if (i < 0 || i >= int(gAi.proj.scripts.size())) return;
        shellPopupMenuAt(*this, at,
                         {blockrows::menuItem(tr(L"Duplicate"), UiIcon::Duplicate, [this, i] {
                              const std::string id = freeId();
                              gAi.viewed.reset();  // (a script of the mod's file that shows does not come into the project with it)
                              aiEdit(tr(L"Duplicate script"), [&](ai::Project& p) {
                                  ai::Doc d = p.scripts[size_t(i)];
                                  d.id = id;
                                  p.scripts.insert(p.scripts.begin() + i + 1, std::move(d));
                                  gAi.sel = i + 1;
                              });
                              sel_ = {}, scroll_ = 0;
                              invalidate();
                          }),
                          blockrows::menuItem(tr(L"Delete"), UiIcon::Delete, [this, i] { deleteScript(i); })},
                         widen(gAi.proj.scripts[size_t(i)].name), {});
    }
    // Selects the Label block `name`, and the view scrolls to it.
    bool findLabel(const std::vector<ai::Node>& l, const ListPath& path, const std::string& name) {
        for (size_t i = 0; i < l.size(); ++i) {
            if (l[i].kind == ai::Node::Kind::Label && l[i].text == name) return sel_ = {path, int(i)}, showSel_ = true, invalidate(), true;
            for (size_t k = 0; k < l[i].lists.size(); ++k) {
                ListPath sub = path;
                sub.push_back(int(i)), sub.push_back(int(k));
                if (findLabel(l[i].lists[k], sub, name)) return true;
            }
        }
        return false;
    }
    // A jump's label (its k-th block parameter).
    void editLabel(const ListPath& list, int index, int k, draw::Rect chip) {
        ai::Doc* d = doc();
        ai::Node* n = d ? nodeIn(*d, list, index) : nullptr;
        if (!n || k >= int(n->labels.size())) return;
        std::vector<std::string> labels;
        labelsOf(d->body, labels);
        std::vector<ListPickItem> items;
        for (const auto& l : labels) items.push_back({widen(l), L"Labels of the script", l});
        items.push_back({L"New label\x2026", L"", "\x01"});
        std::string picked;
        if (!pick(L"Go to a label", items, n->labels[size_t(k)], chip, picked)) return;
        if (picked == "\x01") {
            std::string name;
            if (!type(L"New label", "", chip, name, L"A Label block with this name goes at the end of the script") || name.empty()) return;
            const int s = gAi.sel;
            aiEdit(L"New label", [&](ai::Project& p) {
                ai::Doc& dd = p.scripts[size_t(s)];
                if (ai::Node* x = nodeIn(dd, list, index)) x->labels[size_t(k)] = name;
                ai::Node l = ai::makeNode(ai::Node::Kind::Label);
                l.text = name;
                dd.body.push_back(l);
            });
            invalidate();
            return;
        }
        editNode(list, index, L"Set the label", [&](ai::Node& x) { x.labels[size_t(k)] = picked; });
    }
    // An If's condition.
    void editCondition(const ListPath& list, int index, draw::Rect r) {
        ai::Doc* d = doc();
        ai::Node* n = d ? nodeIn(*d, list, index) : nullptr;
        if (!n) return;
        std::vector<ListPickItem> items;
        for (uint8_t op : ai::conditions())
            if (hasCommand(op)) items.push_back({conditionTitle(op), L"", std::to_string(op)});
        std::string picked;
        if (!pick(L"If", items, std::to_string(n->op), r, picked)) return;
        const uint8_t op = uint8_t(std::atoi(picked.c_str()));
        editNode(list, index, L"Set the condition", [&](ai::Node& x) {
            if (x.op == op) return;
            if (*ai::command(op)->plugin) {
                x.op = op, x.args = ai::makeCommand(op).args, x.args.resize(ai::conditionParams(op).size()), x.text.clear(), x.more.clear();
                return;
            }
            const ai::Node fresh = [&] {
                ai::Node t = ai::makeNode(ai::Node::Kind::If);
                t.op = op, t.args.clear();
                for (const ai::ParamInfo& pi : ai::conditionParams(op)) t.args.push_back(pi.type == ai::Param::Unit ? 0u : pi.type == ai::Param::Percent ? 128u : 1u);
                return t;
            }();
            x.op = op, x.args = fresh.args, x.text.clear(), x.more.clear();
        });
    }
    // Whether the scripts can have the command: a plugin's needs the plugin.
    static bool hasCommand(uint8_t op) {
        const ai::CommandInfo* ci = ai::command(op);
        return ci && (!*ci->plugin || gAi.proj.plugin == ci->plugin);
    }
    static std::wstring conditionTitle(uint8_t op) {
        std::wstring s = aiText(std::string("If ") + ai::conditionSentence(op));
        // ({unit} -> "…": a title for the list)
        std::wstring out;
        bool in = false;
        for (wchar_t ch : s) {
            if (ch == L'{') in = true, out += L"\x2026";
            else if (ch == L'}') in = false;
            else if (!in) out += ch;
        }
        return out;
    }

    // --- Adding and changing blocks -----------------------------------------------------------------------------------
    static std::wstring commandTitle(const ai::CommandInfo& ci) {
        std::wstring out;
        bool in = false;
        for (wchar_t ch : aiText(ci.sentence)) {
            if (ch == L'{') in = true, out += L"\x2026";
            else if (ch == L'}') in = false;
            else if (!in) out += ch;
        }
        return out + L"   (" + widen(ci.name) + L")";
    }
    void addBlock(const ListPath& list, draw::Rect under) {
        std::vector<ListPickItem> items;
        for (const ai::KindInfo& k : ai::kinds())
            if (k.kind != ai::Node::Kind::Command) items.push_back({aiText(k.title), L"Blocks", std::string("k") + k.key});
        for (size_t t = 0; t < gAi.templates.size(); ++t)
            items.push_back({aiText(gAi.templates[t].title) + (gAi.templates[t].from.empty() ? L"" : L" (" + widen(gAi.templates[t].from) + L")"),
                             ai::usesLocation(gAi.templates[t].nodes) ? tr(L"Ready-made at the location") : tr(L"Ready-made"), "t" + std::to_string(t)});
        // (in an Attack's list: the attack commands first)
        for (const ai::CommandInfo& ci : ai::commands())
            if (hasCommand(ci.op)) items.push_back({commandTitle(ci), trigLabelText(ci.group), "c" + std::to_string(ci.op)});
        std::string picked;
        if (!pick(L"Add a block", items, "", under, picked) || picked.empty()) return;
        if (picked[0] == 't') {  // (a ready-made group of blocks)
            const size_t t = size_t(std::atoi(picked.c_str() + 1));
            if (t >= gAi.templates.size()) return;
            int at = 0;
            const bool loc = ai::usesLocation(gAi.templates[t].nodes);
            editList(list, tr(L"Add ") + aiText(gAi.templates[t].title), [&](std::vector<ai::Node>& l) {
                at = int(l.size());
                l.insert(l.end(), gAi.templates[t].nodes.begin(), gAi.templates[t].nodes.end());
                if (ai::Doc* d = doc(); d && loc) d->flags |= 1;  // (Needs a location: Yes, with it)
            });
            sel_ = {list, at};
            return;
        }
        ai::Node n;
        if (picked[0] == 'c') n = ai::makeCommand(uint8_t(std::atoi(picked.c_str() + 1)));
        else
            for (const ai::KindInfo& k : ai::kinds())
                if (picked.substr(1) == k.key) n = ai::makeNode(k.kind);
        if (n.kind == ai::Node::Kind::Label) {
            std::string name;
            if (!type(L"Label", "", under, name, L"The jump commands go to the label by its name") || name.empty()) return;
            n.text = name;
        }
        int at = 0;
        editList(list, L"Add a block", [&](std::vector<ai::Node>& l) {
            l.push_back(n);
            at = int(l.size()) - 1;
        });
        sel_ = {list, at};
    }
    // --- The chosen blocks: the selected one, or several of its list (Shift+click, Ctrl+click) ---
    std::vector<int> chosen() const {
        if (sel_.index < 0) return {};
        if (marks_.size() > 1 && marksOf_ == sel_ && marks_.count(sel_.index)) return {marks_.begin(), marks_.end()};
        return {sel_.index};
    }
    bool isOn(const Sel& s) const {
        const std::vector<int> all = chosen();
        return s.list == sel_.list && std::find(all.begin(), all.end(), s.index) != all.end();
    }
    // The blocks in their order (a kind and a command's number; - off, * chosen; a block's lists in brackets).
    std::string orderLine(const ai::Doc& d) const {
        std::string s = " order=";
        const std::function<void(const std::vector<ai::Node>&, const ListPath&)> list = [&](const std::vector<ai::Node>& v, const ListPath& at) {
            for (int i = 0; i < int(v.size()); ++i) {
                const ai::Node& n = v[size_t(i)];
                s += (i ? "," : "") + std::to_string(int(n.kind)) + "." + std::to_string(int(n.op)) + (n.enabled ? "" : "-") + (isOn({at, i}) ? "*" : "");
                for (int k = 0; k < int(n.lists.size()); ++k) {
                    ListPath in = at;
                    in.push_back(i), in.push_back(k);
                    s += "(", list(n.lists[size_t(k)], in), s += ")";
                }
            }
        };
        list(d.body, {});
        return s;
    }
    void selectBlock(const Sel& s) { sel_ = s, marks_.clear(), anchor_ = s.index, focus_ = -1; }
    void selectRange(const ListPath& list, int first, int count) {
        selectBlock({list, first});
        for (int k = 0; k < count; ++k) marks_.insert(first + k);
        marksOf_ = sel_;
    }
    void selectList() {
        ai::Doc* d = doc();
        const std::vector<ai::Node>* l = d ? listIn(*d, sel_.list) : nullptr;
        if (l && !l->empty()) selectRange(sel_.list, 0, int(l->size())), invalidate();
    }
    void markClick(const Sel& at, bool range) {
        if (sel_.index < 0 || at.list != sel_.list) selectBlock(at);
        else if (range) {
            if (anchor_ < 0) anchor_ = sel_.index;
            marks_.clear();
            for (int k = std::min(anchor_, at.index); k <= std::max(anchor_, at.index); ++k) marks_.insert(k);
            sel_.index = at.index;
        } else {
            const std::vector<int> all = chosen();
            marks_ = {all.begin(), all.end()};
            if (!marks_.erase(at.index)) marks_.insert(at.index), sel_.index = at.index;
            else if (marks_.empty()) marks_ = {at.index};
            else if (sel_.index == at.index) sel_.index = *marks_.begin();
            anchor_ = sel_.index;
        }
        marksOf_ = sel_;
        invalidate();
    }
    void removeSelected() {
        const std::vector<int> all = chosen();
        if (all.empty()) return;
        const ListPath list = sel_.list;
        editList(list, L"Delete a block", [&](std::vector<ai::Node>& l) {
            for (auto it = all.rbegin(); it != all.rend(); ++it)
                if (*it < int(l.size())) l.erase(l.begin() + *it);
        });
        ai::Doc* d = doc();
        std::vector<ai::Node>* l = d ? listIn(*d, list) : nullptr;
        selectBlock({list, l && !l->empty() ? std::min(all.front(), int(l->size()) - 1) : -1});
    }
    // Check for issues: the rules of thumb for the script (adviseScript), with the units that the map places for one player
    // (a script runs for any player). Read each time it shows: the map and the script may have changed.
    void paintIssues(draw::Canvas& c, ai::Doc& d, int x0, int w, int& y) {
        const AppState& app = shellState();
        if (!app.ed || !gAi.advise) return;
        if (issuesPlayer_ < 0) {  // (the first computer player)
            issuesPlayer_ = 0;
            for (int p = 7; p >= 0; --p) {
                const auto ctl = app.ed->player(p).controller;
                if (ctl == stardraft::Editor::Controller::Computer || ctl == stardraft::Editor::Controller::GameComputer) issuesPlayer_ = p;
            }
        }
        std::set<uint32_t> mapUnits;
        for (const auto& u : app.ed->units())
            if (u.owner == issuesPlayer_) mapUnits.insert(u.type);
        const std::vector<ai::Advice> issues = ai::adviseScript(d, *gAi.advise, mapUnits);
        const draw::Rect box{x0, y, x0 + w, y + scale(44) + std::max(1, int(issues.size())) * scale(30)};
        c.roundBox(box, kPanel, kBorder, float(scale(4)));
        int x = x0 + scale(12), ry = y + scale(8);
        const std::wstring lab = tr(L"Map units of");
        c.text({x, ry, x + c.measure(lab), ry + scale(24)}, lab, kText, draw::kLeft | draw::kMiddle);
        x += c.measure(lab) + scale(6);
        wchar_t buf[48];
        std::swprintf(buf, 48, tr(L"Player %d"), issuesPlayer_ + 1);
        const draw::Rect pr{x, ry + scale(1), x + c.measure(buf) + scale(10), ry + scale(23)};
        kitpaint::drawChipFace(c, pr, hot(pr));
        c.text(pr, buf, kTrigBlue, draw::kCenter | draw::kMiddle);
        hit(pr, [this, pr] {
            std::vector<ListPickItem> items;
            for (int p = 0; p < 8; ++p) {
                wchar_t b[48];
                std::swprintf(b, 48, tr(L"Player %d"), p + 1);
                items.push_back({b, L"", std::to_string(p)});
            }
            std::string picked;
            if (pick(L"Player", items, std::to_string(issuesPlayer_), pr, picked) && !picked.empty()) issuesPlayer_ = std::atoi(picked.c_str());
            invalidate();
        }, tr(L"The player who runs the script: the map's units of this player count as built"));
        ry += scale(36);
        if (issues.empty())
            c.text({x0 + scale(12), ry, x0 + w - scale(12), ry + scale(26)}, tr(L"No issues found"), kDim, draw::kLeft | draw::kMiddle);
        for (const ai::Advice& a : issues) {
            const bool fix = !a.add.empty();
            const draw::Rect fr{x0 + w - scale(142), ry + scale(1), x0 + w - scale(12), ry + scale(25)};
            const draw::Rect wr{x0 + scale(36), ry, fix ? fr.left - scale(8) : x0 + w - scale(12), ry + scale(26)};
            c.icon({x0 + scale(12), ry, x0 + scale(30), ry + scale(26)}, int(UiIcon::Warning), kWarn, scale(16));
            c.text(wr, widen(a.text), hot(wr) ? kTrigBlue : kWarn, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            hit(wr, [this, l = a.list, i = a.index] { sel_ = {l, i}, invalidate(); }, widen(a.detail));
            if (fix) {  // (the fix: build steps for what is missing, before the block)
                std::wstring names;
                for (uint32_t u : a.add) names += (names.empty() ? L"" : L", ") + widen(gAi.advise->unitName ? gAi.advise->unitName(u) : std::to_string(u));
                kitpaint::drawButtonFace(c, fr, tr(L"Add buildings"), kitpaint::Tone::Normal, hot(fr) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
                hit(fr, [this, l = a.list, i = a.index, add = a.add] { addBefore(l, i, add); }, tr(L"Add build steps before this block: ") + names);
            }
            ry += scale(30);
        }
        y = box.bottom + scale(12);
    }
    // A warning's fix: a Build step for each unit, before block i of the list.
    void addBefore(const ListPath& path, int i, const std::vector<uint32_t>& add) {
        editList(path, L"Add buildings", [&](std::vector<ai::Node>& l) {
            std::vector<ai::Node> steps;
            for (uint32_t u : add) {
                ai::Node n = ai::makeNode(ai::Node::Kind::BuildStep);
                n.args = {1, u, 80, 0};
                steps.push_back(n);
            }
            l.insert(l.begin() + std::min(i, int(l.size())), steps.begin(), steps.end());
        });
        sel_ = {path, i + int(add.size())};
        invalidate();
    }
    std::vector<ai::Node> chosenNodes() const {
        std::vector<ai::Node> out;
        ai::Doc* d = doc();
        const std::vector<ai::Node>* l = d ? listIn(*d, sel_.list) : nullptr;
        for (int i : chosen())
            if (l && i < int(l->size())) out.push_back((*l)[size_t(i)]);
        return out;
    }
    // Blocks go after the chosen ones, or at the script's end, and are chosen.
    void putAfter(const std::wstring& name, const std::vector<ai::Node>& nodes) {
        if (nodes.empty() || !doc()) return;
        const std::vector<int> all = chosen();
        const ListPath list = all.empty() ? ListPath{} : sel_.list;
        int at = 0;
        editList(list, name, [&](std::vector<ai::Node>& l) {
            at = all.empty() ? int(l.size()) : std::min(all.back() + 1, int(l.size()));
            l.insert(l.begin() + at, nodes.begin(), nodes.end());
        });
        selectRange(list, at, int(nodes.size()));
    }
    void duplicateSelected() { putAfter(L"Duplicate a block", chosenNodes()); }
    void copySelected(bool cut) {
        std::vector<ai::Node> nodes = chosenNodes();
        if (nodes.empty()) return;
        clip_ = std::move(nodes);
        if (cut) removeSelected();
        else setMessage(clip_.size() == 1 ? std::wstring(tr(L"Copied 1 block")) : tr(L"Copied ") + std::to_wstring(clip_.size()) + tr(L" blocks"));
    }
    void paste() { putAfter(L"Paste", clip_); }
    // The chosen blocks go off, or on again when the selected one is off.
    void toggleChosen() {
        const std::vector<int> all = chosen();
        editList(sel_.list, L"Turn a block on or off", [&](std::vector<ai::Node>& l) {
            if (sel_.index < 0 || sel_.index >= int(l.size())) return;
            const bool on = !l[size_t(sel_.index)].enabled;
            for (int i : all)
                if (i < int(l.size())) l[size_t(i)].enabled = on;
        });
    }
    void nudge(int delta) {
        const std::vector<int> all = chosen();
        ai::Doc* d = doc();
        std::vector<ai::Node>* l = d ? listIn(*d, sel_.list) : nullptr;
        if (all.empty() || !l || (delta < 0 ? all.front() <= 0 : all.back() + 1 >= int(l->size()))) return;
        moveChosen(ListPath(sel_.list), delta < 0 ? all.front() - 1 : all.back() + 2);
        showSel_ = true;
    }
    // Up and Down: the block before or after, in the order that they show (also into a list, and out of it). `extend`
    // (Shift): the chosen blocks grow or shrink in their list.
    void step(int delta, bool extend) {
        ai::Doc* d = doc();
        if (!d) return;
        if (extend && sel_.index >= 0) {
            const std::vector<ai::Node>* l = listIn(*d, sel_.list);
            if (l && !l->empty()) markClick({sel_.list, std::clamp(sel_.index + delta, 0, int(l->size()) - 1)}, true), showSel_ = true;
            return;
        }
        std::vector<Sel> all;
        blocksOf(d->body, {}, [&](const ai::Node&, const Sel& at) { all.push_back(at); });
        if (all.empty()) return;
        const auto it = std::find(all.begin(), all.end(), sel_);
        selectBlock(all[size_t(it == all.end() ? 0 : std::clamp(int(it - all.begin()) + delta, 0, int(all.size()) - 1))]);
        showSel_ = true;
        invalidate();
    }
    // All blocks of a list, in the order that they show.
    static void blocksOf(const std::vector<ai::Node>& l, const ListPath& path, const std::function<void(const ai::Node&, const Sel&)>& f) {
        for (size_t i = 0; i < l.size(); ++i) {
            f(l[i], {path, int(i)});
            for (size_t k = 0; k < l[i].lists.size(); ++k) {
                ListPath sub = path;
                sub.push_back(int(i)), sub.push_back(int(k));
                blocksOf(l[i].lists[k], sub, f);
            }
        }
    }
    // A block's sentence as a text: what its row shows.
    static std::wstring sentenceText(const ai::Node& n) {
        const std::vector<ai::ParamInfo> params = ai::nodeParams(n);
        const std::wstring s = aiText(ai::nodeSentence(n));
        std::wstring out;
        for (size_t i = 0; i < s.size(); ++i) {
            const size_t e = s[i] == L'{' ? s.find(L'}', i) : std::wstring::npos;
            if (e == std::wstring::npos) {
                out += s[i];
                continue;
            }
            const std::string name = narrow(s.substr(i + 1, e - i - 1));
            i = e;
            if (n.kind == ai::Node::Kind::Label) out += widen(n.text);
            for (size_t p = 0; p < params.size() && n.kind != ai::Node::Kind::Label; ++p) {
                if (name != params[p].name) continue;
                static const stardraft::Bytes none;
                if (params[p].type == ai::Param::Block) {
                    const int k = aiJumpIndex(params, int(p));
                    out += k < int(n.labels.size()) ? widen(n.labels[size_t(k)]) : tr(L"(a label)");
                } else if (params[p].type == ai::Param::Text) {
                    out += L"\"" + widen(n.text) + L"\"";
                } else {
                    out += aiValueText(params[p], p < n.args.size() ? n.args[p] : 0, p < n.more.size() ? n.more[p] : none);
                }
                break;
            }
        }
        return out;
    }
    // The selected block's next value (by 1), the one before (-1), or the one that Tab is on (0) opens.
    bool editValue(int by) {
        std::vector<std::function<void()>> own;
        for (const Hit& h : hits_)
            if (h.chip && h.list == sel_.list && h.index == sel_.index) own.push_back(h.click);
        if (own.empty()) return false;
        const int next = !by ? std::max(0, focus_) : focus_ < 0 && by < 0 ? int(own.size()) - 1 : focus_ + by;
        focus_ = next < 0 || next >= int(own.size()) ? -1 : next;
        invalidate();
        if (focus_ >= 0) own[size_t(focus_)]();
        return true;
    }
    // Whether the list `dest` is in one of the chosen blocks.
    bool inChosen(const ListPath& dest) const {
        const size_t n = sel_.list.size();
        return dest.size() > n && std::equal(sel_.list.begin(), sel_.list.end(), dest.begin()) && isOn({sel_.list, dest[n]});
    }
    // The chosen blocks go before block `to` of list `dest` (not into one of themselves), and stay chosen.
    void moveChosen(const ListPath& dest, int to) {
        const std::vector<int> all = chosen();
        if (all.empty() || inChosen(dest)) return;
        const ListPath from = sel_.list;
        if (dest == from && to >= all.front() && to <= all.back() + 1 && all.back() - all.front() + 1 == int(all.size())) return;  // (where they are)
        const int s = gAi.sel;
        ListPath dp = dest;
        int at = to, count = 0;
        aiEdit(L"Move a block", [&](ai::Project& p) {
            ai::Doc& d = p.scripts[size_t(s)];
            std::vector<ai::Node>* a = listIn(d, from);
            if (!a || all.back() >= int(a->size())) return;
            // (the destination's place once the blocks are out: a list after them in the same list moves up)
            const auto before = [&](int i) { return int(std::count_if(all.begin(), all.end(), [i](int k) { return k < i; })); };
            if (from.size() < dp.size() && std::equal(from.begin(), from.end(), dp.begin())) dp[from.size()] -= before(dp[from.size()]);
            if (dest == from) at -= before(to);
            std::vector<ai::Node> nodes;
            for (int i : all) nodes.push_back((*a)[size_t(i)]);
            for (auto it = all.rbegin(); it != all.rend(); ++it) a->erase(a->begin() + *it);
            std::vector<ai::Node>* b = listIn(d, dp);
            if (!b) return;
            at = std::clamp(at, 0, int(b->size())), count = int(nodes.size());
            b->insert(b->begin() + at, nodes.begin(), nodes.end());
        });
        if (count) selectRange(dp, at, count);
        invalidate();
    }
    void dropAt(draw::Point pt) {
        drop_ = {};
        int best = INT_MAX;
        for (const Slot& s : slots_) {
            if (pt.x < s.x - scale(20) || inChosen(s.list)) continue;
            const int dist = std::abs(pt.y - s.y);
            if (dist < best) best = dist, drop_ = {s.list, s.index};
        }
    }

    // --- Scripts ------------------------------------------------------------------------------------------------------
    static std::string freeId() {
        for (int n = 1; n < 1000; ++n) {
            char b[8];
            std::snprintf(b, sizeof b, "S%03d", n);
            if (std::none_of(gAi.proj.scripts.begin(), gAi.proj.scripts.end(), [&](const ai::Doc& d) { return d.id == b; }) &&
                std::none_of(aiEntries().begin(), aiEntries().end(), [&](const ai::Entry& e) { return e.id == b; }))
                return b;
        }
        return "S999";
    }
    // (an empty script, or one that does a ready-made behavior: its name, and Needs a location for the location ones,
    // which need no town)
    void newScript(draw::Rect under) {
        std::vector<ListPickItem> items{{tr(L"Empty"), L"", "e"}};
        for (size_t t = 0; t < gAi.templates.size(); ++t)
            items.push_back({aiText(gAi.templates[t].title) + (gAi.templates[t].from.empty() ? L"" : L" (" + widen(gAi.templates[t].from) + L")"),
                             ai::usesLocation(gAi.templates[t].nodes) ? tr(L"Ready-made at the location") : tr(L"Ready-made"), "t" + std::to_string(t)});
        std::string picked;
        if (!pick(L"New script", items, "", under, picked) || picked.empty()) return;
        const size_t t = picked[0] == 't' ? size_t(std::atoi(picked.c_str() + 1)) : gAi.templates.size();
        gAi.viewed.reset();
        aiEdit(L"New script", [&](ai::Project& p) {
            ai::Doc d;
            d.id = freeId(), d.name = "New script", d.flags = 1 | 4;  // (Needs a location and Brood War: always on for a new script)
            if (t < gAi.templates.size()) {
                const ai::Template& tp = gAi.templates[t];
                d.name = tp.title;
                if (!ai::usesLocation(tp.nodes)) d.body.push_back(ai::makeNode(ai::Node::Kind::StartTown));  // (a group at the location: no town)
                d.body.insert(d.body.end(), tp.nodes.begin(), tp.nodes.end());
            } else d.body.push_back(ai::makeNode(ai::Node::Kind::StartTown));
            p.scripts.push_back(std::move(d));
            gAi.sel = int(p.scripts.size()) - 1;
        });
        sel_ = {};
        invalidate();
    }
    static std::vector<ListPickItem> entryItems() {
        std::vector<ListPickItem> items;
        for (size_t i = 0; i < aiEntries().size(); ++i) {
            const ai::Entry& e = aiEntries()[i];
            items.push_back({widen(e.name) + L"   (" + widen(e.id) + L")", e.flags & 2 ? tr(L"Not shown in the game's editor") : e.bw ? tr(L"Brood War") : tr(L"StarCraft"),
                             std::to_string(i)});
        }
        return items;
    }
    // A mod: shows a script of its files. The first change puts it into the mod's scripts, in the place of the file's.
    void openModScript(draw::Rect under) {
        std::string picked, err;
        if (!pick(L"Open a script", entryItems(), "", under, picked) || picked.empty()) return;
        const size_t i = size_t(std::atoi(picked.c_str()));
        if (i >= aiEntries().size()) return;
        if (!aiOpenModScript(aiEntries()[i].id, err)) return setMessage(tr(L"Could not read the script: ") + trMessage(err));
        sel_ = {}, scroll_ = 0, code_.sel = -1;
        invalidate();
    }
    void copyGameScript(draw::Rect under) {
        std::string picked;
        if (!pick(gAi.mod ? L"Copy a script" : L"Copy a game script", entryItems(), "", under, picked)) return;
        const size_t i = size_t(std::atoi(picked.c_str()));
        if (i >= aiEntries().size()) return;
        ai::Script s;
        std::string err;
        if (!aiDecodeEntry(aiEntries()[i], s, err)) return setMessage(tr(L"Could not read the script: ") + trMessage(err));
        gAi.viewed.reset();
        const std::string id = freeId();
        aiEdit(L"Copy a game script", [&](ai::Project& p) {
            ai::Doc d = ai::fromScript(s);
            d.id = id;
            p.scripts.push_back(std::move(d));
            gAi.sel = int(p.scripts.size()) - 1;
        });
        sel_ = {};
        setMessage(tr(L"Copied ") + widen(s.name) + L" (" + widen(s.id) + tr(L") as ") + widen(id));
        invalidate();
    }
    // A script of an aiscript.bin file (a mod's, another map's): picked from the file's scripts, as blocks. Its ID stays
    // when no script of the project has it (a game script's ID: it replaces that script in the map).
    void importFile(draw::Rect under) {
        ShellFilePick fp;
        fp.title = tr(L"Import AI scripts");
        fp.filters = {{tr(L"AI script files (*.bin)"), L"*.bin"}};
        const std::filesystem::path f = shellPickFile(fp);
        if (f.empty()) return;
        stardraft::Bytes bytes;
        {
            std::ifstream in(f, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        // (a script's code can be in the bwscript.bin beside it; that file has no table of its own that says so)
        const auto beside = [&](const char* name) {
            std::ifstream in(f.parent_path() / name, std::ios::binary);
            return stardraft::Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        };
        stardraft::Bytes bw = beside("bwscript.bin");
        std::string file = narrow(f.filename().wstring());
        std::transform(file.begin(), file.end(), file.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        if (file == "bwscript.bin") bw = std::move(bytes), bytes = beside("aiscript.bin");
        std::vector<ai::Entry> entries;
        for (const ai::Entry& e : ai::readEntries(bytes, &bw))
            if (e.offset) entries.push_back(e);
        if (entries.empty()) return setMessage(tr(L"The file has no AI scripts that StarDraft can read: ") + f.filename().wstring());
        std::vector<ListPickItem> items;
        for (size_t i = 0; i < entries.size(); ++i) {
            std::wstring name;
            for (const ai::Entry& g : gAi.gameEntries)
                if (g.id == entries[i].id) name = widen(g.name);
            items.push_back({widen(entries[i].id) + (name.empty() ? L"" : L"   " + name), L"", std::to_string(i)});
        }
        std::string picked;
        if (!pick(L"Import a script", items, "", under, picked)) return;
        const size_t i = size_t(std::atoi(picked.c_str()));
        if (i >= entries.size()) return;
        ai::Script s;
        std::string err;
        if (!ai::decode(entries[i].bw ? bw : bytes, entries[i], s, err)) return setMessage(tr(L"Could not read the script: ") + trMessage(err));
        gAi.viewed.reset();
        const bool taken = std::any_of(gAi.proj.scripts.begin(), gAi.proj.scripts.end(), [&](const ai::Doc& d) { return d.id == s.id; });
        const std::string id = taken ? freeId() : s.id;
        aiEdit(L"Import a script", [&](ai::Project& p) {
            ai::Doc d = ai::fromScript(s);
            d.id = id, d.name = s.id + " from " + narrow(f.filename().wstring());
            p.scripts.push_back(std::move(d));
            gAi.sel = int(p.scripts.size()) - 1;
        });
        sel_ = {};
        setMessage(tr(L"Imported ") + widen(s.id) + tr(L" as ") + widen(id));
        invalidate();
    }
    void deleteScript(int i) {
        if (i < 0 || i >= int(gAi.proj.scripts.size())) return;
        const ai::Doc& gone = gAi.proj.scripts[size_t(i)];
        setMessage(tr(L"Deleted ") + widen(gone.name.empty() ? gone.id : gone.name));  // (before the edit: a problem of its save shows)
        gAi.viewed.reset();
        aiEdit(L"Delete a script", [&](ai::Project& p) { p.scripts.erase(p.scripts.begin() + i); });
        sel_ = {};
        invalidate();
    }

    // --- Painting -----------------------------------------------------------------------------------------------------
    void paintSide(draw::Canvas& c) {
        const int w = sideW();
        c.fill({0, 0, w, height()}, kPanel);
        c.fill({w - 1, 0, w, height()}, kBorder);
        int y = scale(12);
        c.text({scale(12), y, w, y + scale(24)}, tr(L"Scripts"), kDim, draw::kLeft | draw::kMiddle);
        y += scale(30);
        const bool searches = gAi.proj.scripts.size() > kFewScripts;
        search_.setVisible(searches);
        if (searches) search_.setFrame({scale(6), y, w - scale(6), y + scale(28)}), y += scale(34);
        std::wstring want = searches ? search_.text() : std::wstring();
        for (wchar_t& ch : want) ch = wchar_t(std::towlower(ch));
        std::vector<int> shown;
        for (int i = 0; i < int(gAi.proj.scripts.size()); ++i) {
            std::wstring low = widen(gAi.proj.scripts[size_t(i)].name) + L" " + widen(gAi.proj.scripts[size_t(i)].id);
            for (wchar_t& ch : low) ch = wchar_t(std::towlower(ch));
            if (low.find(want) != std::wstring::npos) shown.push_back(i);
        }
        found_ = int(shown.size());
        // The scripts scroll; the rows that add one stay under them, over the foot.
        const int rowH = scale(44), content = rowH * (int(shown.size()) + (gAi.viewed ? 1 : 0)) + (aiShownCount() && !shown.empty() ? 0 : scale(30)), room = std::max(rowH, height() - scale(78) - scale(6) - scale(36) * (gAi.mod ? 4 : 3) - y);
        const draw::Rect list{0, y, w - 1, y + std::min(content, room)};
        if (std::exchange(sideShown_, gAi.sel) != gAi.sel) {
            const int at = aiViewing() ? int(shown.size()) : int(std::find(shown.begin(), shown.end(), gAi.sel) - shown.begin());
            if (at * rowH < sideAt_) sideAt_ = at * rowH;
            if ((at + 1) * rowH > sideAt_ + list.height()) sideAt_ = (at + 1) * rowH - list.height();
        }
        sideAt_ = std::clamp(sideAt_, 0, std::max(0, content - list.height()));
        c.pushClip(list);
        const size_t firstHit = hits_.size();
        y -= sideAt_;
        for (const int i : shown) {
            const ai::Doc& d = gAi.proj.scripts[size_t(i)];
            const draw::Rect r{scale(6), y, w - scale(6), y + scale(40)};
            const bool on = i == gAi.sel, over = hot(r);
            kitpaint::drawListRow(c, r, on, over);
            c.text({r.left + scale(8), r.top + scale(2), r.right - scale(30), r.top + scale(21)}, widen(d.name.empty() ? std::string("(no name)") : d.name), kitpaint::rowText(on),
                   draw::kLeft | draw::kMiddle | draw::kEllipsis);
            bool bad = false;
            for (const std::string& p : gAi.problems) bad = bad || p.rfind(d.id + ":", 0) == 0;
            c.text({r.left + scale(8), r.top + scale(20), r.right - scale(30), r.bottom - scale(2)}, widen(d.id) + (bad ? tr(L"   has problems") : L""),
                   bad ? kTrigRed : kDim, draw::kLeft | draw::kMiddle);
            hit(r, [this, i] { gAi.sel = i, sel_ = {}, scroll_ = 0, invalidate(); }, widen(d.name) + L" (" + widen(d.id) + L")");
            hits_.back().menu = [this, i](draw::Point at) { scriptMenu(i, at); };
            if (over || on) {
                const draw::Rect del{r.right - scale(28), r.top + scale(8), r.right - scale(4), r.top + scale(32)};
                kitpaint::drawIconFace(c, del, UiIcon::Delete, kitpaint::Tone::Danger, false, hot(del));
                hit(del, [this, i] { deleteScript(i); }, tr(L"Delete the script"));  // (no question: Undo brings it back, UX-42)
            }
            y += scale(44);
        }
        if (gAi.viewed) {  // (a script of the mod's files, not changed yet)
            const draw::Rect r{scale(6), y, w - scale(6), y + scale(40)};
            const int i = int(gAi.proj.scripts.size());
            kitpaint::drawListRow(c, r, aiViewing(), hot(r));
            c.text({r.left + scale(8), r.top + scale(2), r.right - scale(8), r.top + scale(21)}, widen(gAi.viewed->name), kitpaint::rowText(aiViewing()), draw::kLeft | draw::kMiddle | draw::kEllipsis);
            c.text({r.left + scale(8), r.top + scale(20), r.right - scale(8), r.bottom - scale(2)}, widen(gAi.viewed->id) + tr(L"   no changes"), kDim, draw::kLeft | draw::kMiddle);
            hit(r, [this, i] { gAi.sel = i, sel_ = {}, scroll_ = 0, invalidate(); }, tr(L"A change replaces this script in the mod"));
            y += scale(44);
        }
        if (!aiShownCount() || (shown.empty() && !gAi.viewed)) c.text({scale(14), y, w, y + scale(24)}, tr(L"None"), kDim, draw::kLeft | draw::kMiddle);
        c.popClip();
        for (size_t k = firstHit; k < hits_.size(); ++k) hits_[k].r.top = std::max(hits_[k].r.top, list.top), hits_[k].r.bottom = std::max(hits_[k].r.top, std::min(hits_[k].r.bottom, list.bottom));  // (what scrolled out takes no clicks)
        if (content > list.height()) {  // where the list is: a thin bar at its right edge
            const int h = std::max(scale(20), list.height() * list.height() / content), at = list.top + (list.height() - h) * sideAt_ / std::max(1, content - list.height());
            kitpaint::drawBox(c, {w - scale(5), at, w - scale(2), at + h}, kBorderStrong, draw::kNone, 2);
        }
        y = list.bottom + scale(6);
        const draw::Rect add{scale(6), y, w - scale(6), y + scale(30)};
        kitpaint::drawAddRowFace(c, add, tr(L"New script\x2026"), hot(add));
        hit(add, [this, add] { newScript(add); }, tr(L"Add an empty script or a ready-made one"));
        y += scale(36);
        if (gAi.mod) {
            const draw::Rect open{scale(6), y, w - scale(6), y + scale(30)};
            kitpaint::drawAddRowFace(c, open, tr(L"Open a script\x2026"), hot(open));
            hit(open, [this, open] { openModScript(open); }, tr(L"Open a script from the mod"));
            y += scale(36);
        }
        const draw::Rect copy{scale(6), y, w - scale(6), y + scale(30)};
        kitpaint::drawAddRowFace(c, copy, gAi.mod ? tr(L"Copy a script\x2026") : tr(L"Copy a game script\x2026"), hot(copy));
        hit(copy, [this, copy] { copyGameScript(copy); }, gAi.mod ? tr(L"Add a copy of a script with a new ID") : tr(L"Add a game script as blocks that can be edited"));
        y += scale(36);
        const draw::Rect imp{scale(6), y, w - scale(6), y + scale(30)};
        kitpaint::drawAddRowFace(c, imp, tr(L"Import from a file\x2026"), hot(imp));
        hit(imp, [this, imp] { importFile(imp); }, tr(L"Add a script from an aiscript.bin file as blocks"));
        // (the file's settings and its room, at the bottom)
        const int by = height() - scale(78);
        c.fill({0, by, w - 1, by + 1}, kBorder);
        const draw::Rect keep{scale(12), by + scale(10), w - scale(8), by + scale(34)};
        if (gAi.map || gAi.mod) {  // (a Cosmonarchy map's file has its scripts only: the game's stay in the game's files; a mod keeps them all)
            wchar_t r[96];
            if (gAi.space == ai::kNoLimit) std::swprintf(r, 96, L"%ls", tr(L"No size limit"));
            else std::swprintf(r, 96, tr(L"Room left: %zu bytes"), gAi.space);
            c.text({scale(12), by + scale(42), w - scale(8), by + scale(66)}, r, gAi.space < 512 ? kTrigRed : kDim, draw::kLeft | draw::kMiddle);
            if (!gAi.dropped.empty()) {
                std::swprintf(r, 96, tr(L"No room for %zu game scripts"), gAi.dropped.size());
                c.text(keep, r, kTrigRed, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                std::wstring ids;
                for (const std::string& id : gAi.dropped) ids += (ids.empty() ? L"" : L", ") + widen(id);
                hit(keep, nullptr, ids + L"\n" + tr(L"The aise plugin (Mod page) gives room for all scripts"));
            }
            return;
        }
        const ai::Keep kp = gAi.proj.keep;
        wchar_t usedText[96];
        std::swprintf(usedText, 96, tr(L"Game scripts: run by triggers (%zu)"), gAi.proj.used.size());
        const std::wstring keepText = kp == ai::Keep::Auto || kp == ai::Keep::All ? tr(L"Game scripts: automatic")
                                      : kp == ai::Keep::Used   ? std::wstring(usedText)
                                      : kp == ai::Keep::Melee  ? tr(L"Game scripts: trigger actions and melee AI")
                                      : kp == ai::Keep::Actions ? tr(L"Game scripts: trigger actions")
                                                               : tr(L"Game scripts: none");
        kitpaint::drawChipFace(c, keep, hot(keep));
        c.text({keep.left + scale(6), keep.top, keep.right, keep.bottom}, keepText, kTrigBlue, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        hit(keep, [this, keep] {
            std::string picked;
            if (!pick(L"The game's scripts in the map",
                      {{L"Automatic", L"", "auto"},
                       {L"Run by triggers", L"", "used"},
                       {L"Trigger actions and melee AI", L"", "melee"},
                       {L"Trigger actions", L"", "actions"},
                       {L"None", L"", "none"}},
                      ai::keepKey(gAi.proj.keep), keep, picked))
                return;
            aiEdit(L"Game scripts", [&](ai::Project& p) {
                for (ai::Keep k : {ai::Keep::Auto, ai::Keep::Used, ai::Keep::Melee, ai::Keep::Actions, ai::Keep::None})
                    if (picked == ai::keepKey(k)) p.keep = k;
            });
            invalidate();
        }, tr(L"Which of the game's AI scripts stay in the map with this project's scripts"));
        wchar_t b[96];
        std::swprintf(b, 96, tr(L"Room left: %zu bytes"), gAi.space);
        c.text({scale(12), by + scale(42), w - scale(8), by + scale(66)}, b, gAi.space < 512 ? kTrigRed : kDim, draw::kLeft | draw::kMiddle);
    }

    void paintScript(draw::Canvas& c) {
        ai::Doc* d = doc();
        const int area = width() - sideW();
        codeW_ = d && gDock.aiCode ? std::min(area / 2, std::max(scale(380), area * 2 / 5)) : 0;
        const int right = width() - codeW_;
        const int x0 = sideW() + scale(24), w = right - x0 - scale(24);
        const int infoH = scale(170);
        viewH_ = height() - infoH;
        if (codeW_) paintCode(c, *d, {right, 0, width(), height()});
        if (!d) {
            c.text({x0, scale(24), x0 + w, scale(48)}, gAi.mod ? tr(L"Open a script of the mod, or make a new one") : tr(L"No AI scripts yet. Make one with New script, or Copy a game script to change it."), kDim, draw::kLeft | draw::kMiddle);
            return;
        }
        slots_.clear();
        c.pushClip({sideW(), 0, right, viewH_});
        int y = scale(16) - scroll_;
        // The name (large; a click renames it), then the ID and the settings as chips.
        {
            const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
            const std::wstring name = widen(d->name.empty() ? std::string("(no name)") : d->name);
            const draw::Rect t{x0, y, x0 + std::min(w, c.measure(name) + scale(4)), y + scale(32)};
            c.text(t, name, hot(t) ? kTrigBlue : kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            c.setFont(of);
            hit(t, [this, t] {
                std::string name;
                if (ai::Doc* dd = doc(); dd && type(L"Script name", dd->name, t, name)) aiEdit(L"Rename the script", [&](ai::Project& p) { p.scripts[size_t(gAi.sel)].name = name; });
                invalidate();
            }, tr(L"Rename (the name shows only in StarDraft)"));
            y += scale(40);
        }
        {
            int x = x0;
            auto word = [&](const std::wstring& s) {
                const int tw = c.measure(s);
                c.text({x, y, x + tw, y + scale(24)}, s, kText, draw::kLeft | draw::kMiddle);
                x += tw + scale(4);
            };
            auto chip = [&](const std::wstring& s, std::function<void(draw::Rect)> f, const std::wstring& tip, bool bad = false) {
                const int tw = c.measure(s) + scale(10);
                const draw::Rect r{x, y + scale(1), x + tw, y + scale(23)};
                kitpaint::drawChipFace(c, r, hot(r), false, bad);
                c.text(r, s, bad ? kTrigRed : kTrigBlue, draw::kCenter | draw::kMiddle);
                hit(r, [f, r] { f(r); }, tip);
                x += tw + scale(12);
            };
            bool badId = d->id.size() != 4;
            word(tr(L"ID"));
            chip(widen(d->id), [this](draw::Rect r) {
                std::string id;
                if (ai::Doc* dd = doc(); dd && type(L"Script ID", dd->id, r, id, gAi.map ? L"4 letters or digits. run_aiscript in a trigger Comment runs the script by it. A game script's ID is allowed: the game's script stays." : L"4 letters or digits. A game script ID replaces that game script."))
                    aiEdit(L"Set the ID", [&](ai::Project& p) { p.scripts[size_t(gAi.sel)].id = id; });
                invalidate();
            }, tr(L"The 4-letter ID that Run AI script uses"), badId);
            if (gAi.map) {  // (the mod's command in a trigger Comment; its player: the game's number, Player 1 is 0)
                const std::wstring s = tr(L"Run with run_aiscript in a Comment");
                const draw::Rect r{x, y, x + c.measure(s), y + scale(24)};
                c.text(r, s, kDim, draw::kLeft | draw::kMiddle);
                hit(r, [] {}, tr(L"In a trigger Comment: run_aiscript, this ID, the player (Player 1 is 0) and the location"));
                x = r.right + scale(12);
            } else if (d->flags & 1 || ai::usesLocation(d->body)) {  // (from the blocks: Start town and the commands at the location)
                const std::wstring s = tr(L"Run with Run AI script at location");
                const draw::Rect r{x, y, x + c.measure(s), y + scale(24)};
                c.text(r, s, kDim, draw::kLeft | draw::kMiddle);
                hit(r, [] {}, tr(L"Start town and the commands at the location use the location"));
                x = r.right + scale(12);
            }
            const draw::Rect tr_{x0 + w - scale(28), y - scale(1), x0 + w, y + scale(27)};
            kitpaint::drawButtonFace(c, tr_, L"", kitpaint::Tone::Normal, gDock.aiCode ? kitpaint::ButtonState::Down : hot(tr_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            c.icon(tr_, int(UiIcon::Code), gDock.aiCode ? kTrigBlue : kDim, scale(16));
            hit(tr_, [this] { gDock.aiCode = !gDock.aiCode, codeScroll_ = 0, saveDock(), invalidate(); }, gDock.aiCode ? tr(L"Hide the code") : tr(L"Show the code"));
            const std::wstring cl = tr(L"Check for issues");
            const draw::Rect cr{tr_.left - scale(8) - c.measure(cl) - scale(24), y, tr_.left - scale(8), y + scale(26)};
            kitpaint::drawButtonFace(c, cr, cl, kitpaint::Tone::Normal, issuesOpen_ ? kitpaint::ButtonState::Down : hot(cr) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hit(cr, [this] { issuesOpen_ = !issuesOpen_, invalidate(); }, tr(L"Show the blocks that can stop the computer"));
            find_ = {cr.left - scale(36), y - scale(1), cr.left - scale(8), y + scale(27)};
            kitpaint::drawButtonFace(c, find_, L"", kitpaint::Tone::Normal, hot(find_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            c.icon(find_, int(UiIcon::Search), kDim, scale(16));
            hit(find_, [this] { findBlock(); }, tr(L"Find a block of this script and go to it (Ctrl+F)"));
            y += scale(36);
            if (issuesOpen_) paintIssues(c, *d, x0, w, y);
        }
        // The script's problems.
        for (const std::string& p : gAi.problems)
            if (p.rfind(d->id + ":", 0) == 0 || p.find(':') == std::string::npos || d->id.size() != 4) {
                c.icon({x0, y, x0 + scale(18), y + scale(22)}, int(UiIcon::Error), kTrigRed, scale(16));
                c.text({x0 + scale(24), y, x0 + w, y + scale(22)}, widen(p), kTrigRed, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                y += scale(24);
            }
        y += scale(6);
        // (a script of a mod can have thousands of blocks: the heights stay from the paint before, and only the blocks in view are painted)
        const std::string& now = gAi.at < gAi.steps.size() ? gAi.steps[gAi.at].first : d->id;
        const std::string about = d->id + " " + (aiViewing() ? std::to_string(gAi.viewedRead) : "") + " " + std::to_string(gAi.sel) + " " + std::to_string(w) + " " + std::to_string(scale(1000)) + narrow(tr(L"Add block"));
        if (rowsText_ != now || rowsAbout_ != about) {
            rowsText_ = now, rowsAbout_ = about, rowH_.clear();
            std::vector<std::string> labels;
            labelsOf(d->body, labels);
            labels_ = {labels.begin(), labels.end()};
        }
        row_ = 0;
        paintList(c, *d, d->body, {}, x0, w, y, false);
        rowH_.resize(row_);
        contentH_ = y + scroll_ + scale(40);
        if (drag_.dragging() && drop_.index >= 0)
            for (const Slot& s : slots_)
                if (s.list == drop_.list && s.index == drop_.index) blockrows::drawDropMark(c, s.x, s.w, s.y);
        c.popClip();
        paintInfo(c, {sideW(), viewH_, right, height()});
    }
    // The code pane: the script's commands as the game reads them, one line each (offset, bytes, command and values),
    // under the label of each block; the commands of the selected block (of the script's top list) are marked.
    void paintCode(draw::Canvas& c, const ai::Doc& d, draw::Rect r) {
        c.fill(r, kPanel);
        c.fill({r.left, r.top, r.left + 1, r.bottom}, kBorder);
        // (the compiled script, again only after an edit or another script: paint runs at each mouse move)
        const std::string& now = gAi.at < gAi.steps.size() ? gAi.steps[gAi.at].first : std::string();
        if (code_.text != now || code_.sel != gAi.sel || code_.doc != &d || now.empty()) {
            code_.text = now, code_.sel = gAi.sel, code_.doc = &d;
            code_.problems.clear();
            ai::compile(d, code_.s, code_.problems, &code_.ranges);
            code_.lines = ai::listing(code_.s);
        }
        const ai::Script& s = code_.s;
        const std::vector<ai::ListingLine>& lines = code_.lines;
        const std::vector<std::string>& problems = code_.problems;
        // the commands that the selected block of the top list makes (In parallel: its thread's too)
        static const std::vector<std::pair<size_t, size_t>> none;
        const auto& marks = sel_.list.empty() && sel_.index >= 0 && sel_.index < int(code_.ranges.size()) ? code_.ranges[size_t(sel_.index)] : none;
        auto marked = [&](size_t i) {
            for (const auto& [m0, m1] : marks)
                if (i >= m0 && i < m1) return true;
            return false;
        };
        // (the places that compile names: "@start", "@3")
        auto labelText = [](const std::string& l) { return l == "@start" ? std::string("start") : l.size() > 1 && l[0] == '@' ? "L" + l.substr(1) : l; };
        const draw::Font prev = c.setFont(c.font(draw::FontDesc{draw::Face::Mono, 0}));
        const int lineH = scale(20), cw = std::max(1, c.measure(L"0"));
        const int xo = r.left + scale(16), xb = xo + 6 * cw, xn = xb + 3 * 6 * cw + cw;
        c.pushClip(r);
        int y = r.top + scale(12) - codeScroll_;
        {
            const std::wstring head = widen(d.id) + L"  " + std::to_wstring(ai::codeSize(s)) + tr(ai::codeSize(s) == 1 ? L" byte" : L" bytes");
            c.text({xo, y, r.right - scale(12), y + lineH}, head, kDim, draw::kLeft | draw::kMiddle);
            y += lineH + scale(6);
        }
        size_t block = size_t(-1);
        for (size_t i = 0; i < lines.size(); ++i) {
            const ai::ListingLine& l = lines[i];
            if (l.block != block) {
                block = l.block;
                if (i) y += scale(4);
                c.text({xo, y, r.right, y + lineH}, widen(labelText(s.blocks[block].label) + ":"), kTrigAmber, draw::kLeft | draw::kMiddle);
                y += lineH;
            }
            if (y + lineH >= r.top && y <= r.bottom) {
                if (marked(i)) {
                    c.fill({r.left + 1, y, r.right, y + lineH}, kAccent, 30);
                    c.fill({r.left + 1, y, r.left + scale(3), y + lineH}, kAccent);
                }
                wchar_t off[8];
                swprintf(off, 8, L"%04zX", l.offset);
                c.text({xo, y, xb, y + lineH}, off, kFaint, draw::kLeft | draw::kMiddle);
                std::wstring hex;
                for (size_t k = 0; k < l.bytes.size() && k < 6; ++k) {
                    wchar_t h[4];
                    swprintf(h, 4, L"%02X ", l.bytes[k]);
                    hex += h;
                }
                if (l.bytes.size() > 6) hex.back() = L'\x2026';
                c.text({xb, y, xn, y + lineH}, hex, kDim, draw::kLeft | draw::kMiddle);
                const ai::CommandInfo* ci = ai::command(l.command->op);
                const std::wstring name = ci ? widen(ci->name) : L"op" + std::to_wstring(l.command->op);
                int x = xn;
                c.text({x, y, r.right, y + lineH}, name, kTrigBlue, draw::kLeft | draw::kMiddle);
                x += c.measure(name) + cw;
                if (ci)
                    for (size_t k = 0, texts = 0; k < ci->params.size() && k < l.command->args.size(); ++k) {
                        const bool jump = ci->params[k].type == ai::Param::Block;
                        const uint32_t a = l.command->args[k];
                        const std::wstring v = jump ? widen(a < s.blocks.size() ? labelText(s.blocks[a].label) : std::string("?"))
                                               : ci->params[k].type == ai::Param::Text ? L"\"" + widen(ai::textPart(l.command->text, texts++, ai::textCount(*ci))) + L"\""
                                                                                       : widen(ai::valueText(ci->params[k].type, a, k < l.command->more.size() ? l.command->more[k] : stardraft::Bytes{}));
                        c.text({x, y, r.right - scale(8), y + lineH}, v, jump ? kTrigAmber : kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                        x += c.measure(v) + cw;
                    }
            }
            y += lineH;
        }
        for (const std::string& p : problems) {
            c.text({xo, y + scale(6), r.right - scale(12), y + scale(6) + lineH}, widen(p), kTrigRed, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            y += lineH;
        }
        codeH_ = y + codeScroll_ + scale(24) - r.top;
        if (const int most = std::max(0, codeH_ - r.height()); codeScroll_ > most) codeScroll_ = most, invalidate();  // (a shorter script)
        c.popClip();
        c.setFont(prev);
    }
    void setFlag(uint32_t bit, draw::Rect r, const wchar_t* what) {
        ai::Doc* d = doc();
        if (!d) return;
        std::string picked;
        if (!pick(what, {{L"Yes", L"", "1"}, {L"No", L"", "0"}}, d->flags & bit ? "1" : "0", r, picked) || picked == (d->flags & bit ? "1" : "0")) return;
        aiEdit(L"Set the script's settings", [&](ai::Project& p) {
            auto& f = p.scripts[size_t(gAi.sel)].flags;
            f = picked == "1" ? f | bit : f & ~bit;
        });
        invalidate();
    }

    // A block's sentence: its words, its values as chips. Returns the height.
    int sentence(draw::Canvas& c, ai::Node& n, const ListPath& list, int index, int x0, int y0, int width, bool dim) {
        const int lineH = blockrows::lineH();
        const bool own = sel_.index == index && sel_.list == list;
        chipNo_ = 0;
        int x = x0, y = y0;
        const std::vector<ai::ParamInfo> params = ai::nodeParams(n);
        const std::wstring s = aiText(ai::nodeSentence(n));
        auto put = [&](const std::wstring& word, bool chip, std::function<void(draw::Rect)> click, bool bad, const std::wstring& tip, ChipDo more = {}) {
            const int pad = chip ? scale(5) : 0, full = c.measure(word) + 2 * pad, tw = chip ? std::min(full, width) : full;
            if (!chip && !word.empty() && std::wstring(L",.)/\xFF0C\xFF1A\xFF09").find(word[0]) != std::wstring::npos && x > x0) x -= scale(4);  // (", priority": no gap after the chip)
            if (x > x0 && x + tw > x0 + width) x = x0, y += lineH;
            const draw::Rect r{x, y, x + tw, y + lineH};
            if (chip) {
                const draw::Rect cr{r.left, r.top + scale(2), r.right, r.bottom - scale(2)};
                kitpaint::drawChipFace(c, cr, hot(cr), dim, bad && !dim, own && focus_ == chipNo_);
                ++chipNo_;
                c.text({r.left + pad, r.top, r.right - pad, r.bottom}, word, dim ? kFaint : bad ? kTrigRed : kTrigBlue, draw::kLeft | draw::kMiddle | (full > tw ? draw::kEllipsis : 0));
                hits_.push_back({cr, [click, cr] { click(cr); }, tip, false, list, index, std::move(more.step), std::move(more.menu), more.param, true});
                if (more.remove && hot(cr)) {
                    const draw::Rect xr{cr.right - scale(14), cr.top, cr.right, cr.top + scale(14)};
                    c.fill(xr, kCtl);
                    kitpaint::drawGlyph(c, xr, UiIcon::Close, hot(xr) ? kTrigRed : kText, 10);
                    hits_.push_back({xr, more.remove, tr(L"Remove"), false, list, index});
                }
            } else if (click) {
                const bool over = hot(r);
                c.text(r, word, dim ? kFaint : over ? kTrigBlue : kAccent, draw::kLeft | draw::kMiddle);
                if (over) c.line(r.left, r.bottom - scale(4), r.right, r.bottom - scale(4), kTrigBlue);
                hits_.push_back({r, [click, r] { click(r); }, tip, false, list, index});
            } else {
                c.text(r, word, dim ? kFaint : kText, draw::kLeft | draw::kMiddle);
            }
            x += tw + (chip ? scale(4) : 0);
        };
        const PutWord putWord = [&](const std::wstring& w) { put(w + L" ", false, nullptr, false, L""); };
        const PutChip putChip = [&](const std::wstring& w, const std::wstring& tip, ChipDo act) {
            const auto click = act.click;
            put(w, true, click, false, tip, std::move(act));
        };
        // (the words; "{name}": a value)
        size_t i = 0;
        std::wstring word;
        const bool isIf = n.kind == ai::Node::Kind::If;
        auto flush = [&] {
            if (word.empty()) return;
            if (isIf && word != L"If ") {  // (an If's condition words: a link that changes the condition)
                std::wstringstream ss(word);
                std::wstring w;
                while (ss >> w) put(w + L" ", false, [this, list, index](draw::Rect r) { editCondition(list, index, r); }, false, tr(L"Change the condition"));
            } else {
                std::wstringstream ss(word);
                std::wstring w;
                while (ss >> w) put(w + L" ", false, nullptr, false, L"");
            }
            word.clear();
        };
        while (i < s.size()) {
            if (s[i] == L'{') {
                const size_t e = s.find(L'}', i);
                if (e == std::wstring::npos) break;
                flush();
                const std::string name = narrow(s.substr(i + 1, e - i - 1));
                i = e + 1;
                int p = -1;
                for (size_t k = 0; k < params.size(); ++k)
                    if (name == params[k].name) p = int(k);
                if (n.kind == ai::Node::Kind::Label) {
                    put(widen(n.text.empty() ? std::string("(no name)") : n.text), true, [this, list, index](draw::Rect r) {
                        std::string text;
                        ai::Doc* d = doc();
                        ai::Node* x = d ? nodeIn(*d, list, index) : nullptr;
                        if (!x || !type(L"Label", x->text, r, text, L"The jump commands go to the label by its name")) return;
                        // (the jumps to it follow the new name)
                        const std::string old = x->text;
                        aiEdit(L"Rename the label", [&](ai::Project& pr) {
                            ai::Doc& dd = pr.scripts[size_t(gAi.sel)];
                            std::function<void(std::vector<ai::Node>&)> walk = [&](std::vector<ai::Node>& l) {
                                for (ai::Node& m : l) {
                                    for (std::string& t : m.labels)
                                        if (t == old) t = text;
                                    for (auto& sub : m.lists) walk(sub);
                                }
                            };
                            walk(dd.body);
                            if (ai::Node* y = nodeIn(dd, list, index)) y->text = text;
                        });
                        invalidate();
                    }, n.text.empty(), tr(L"Rename the label (the jumps to it follow)"));
                    continue;
                }
                if (p < 0) continue;
                const ai::ParamInfo& pi = params[size_t(p)];
                if (pi.type == ai::Param::Block) {
                    const int k = aiJumpIndex(params, p);
                    if (const ai::CommandInfo* ci = ai::command(n.op); n.kind == ai::Node::Kind::Command && ci && !ai::usesBlock(*ci, n.args)) {  // (aise: "set to", "wait until")
                        put(tr(L"then continue"), false, nullptr, false, L"");
                        continue;
                    }
                    const std::string l = k < int(n.labels.size()) ? n.labels[size_t(k)] : std::string();
                    const bool bad = l.empty() || !labels_.count(l);
                    put(l.empty() ? tr(L"(a label)") : widen(l), true, [this, list, index, k](draw::Rect r) { editLabel(list, index, k, r); }, bad,
                        bad ? tr(L"The script has no label with this name") : tr(L"The label it goes to"), {nullptr, nullptr, bad ? std::function<void(draw::Point)>() : [this, l](draw::Point at) {
                            shellPopupMenuAt(*this, at, {blockrows::menuItem(tr(L"Go to label"), UiIcon::OpenExternal, [this, l] {
                                if (ai::Doc* d = doc()) findLabel(d->body, {}, l);
                            })}, widen(l), {});
                        }});
                } else if (pi.type == ai::Param::Text) {
                    // (a command with more than one text: a line of Node::text for each)
                    size_t at = 0, count = 0;
                    for (int q = 0; q < int(params.size()); ++q) count += params[size_t(q)].type == ai::Param::Text, at += params[size_t(q)].type == ai::Param::Text && q < p;
                    const std::string part = ai::textPart(n.text, at, count);
                    put(part.empty() ? L"(" + trigLabelText(pi.name) + L")" : L"\"" + widen(part) + L"\"", true, [this, list, index, at, count](draw::Rect r) {
                        std::string text;
                        ai::Doc* d = doc();
                        ai::Node* x = d ? nodeIn(*d, list, index) : nullptr;
                        if (!x || !type(L"Text", ai::textPart(x->text, at, count), r, text)) return;
                        std::replace(text.begin(), text.end(), '\n', ' ');
                        editNode(list, index, L"Set the text", [&](ai::Node& m) {
                            std::string all;
                            for (size_t q = 0; q < std::max<size_t>(1, count); ++q) all += (q ? "\n" : "") + (q == at ? text : ai::textPart(m.text, q, count));
                            m.text = all;
                        });
                    }, false, trigLabelText(pi.name));
                } else {
                    const uint32_t v = p < int(n.args.size()) ? n.args[size_t(p)] : 0;
                    static const stardraft::Bytes none;
                    const stardraft::Bytes& more = p < int(n.more.size()) ? n.more[size_t(p)] : none;
                    std::wstring tip = pi.type == ai::Param::Frames ? std::to_wstring(v) + tr(L" game frames") : trigLabelText(pi.name);
                    if (pi.type == ai::Param::Units && !more.empty()) {  // (the whole list)
                        tip += L":";
                        for (uint32_t u : ai::unitList(v, more)) tip += L"\n" + aiValueText(pi, u);
                    }
                    ChipDo act;
                    act.param = p;
                    act.click = [this, list, index, p](draw::Rect r) { editValue(list, index, p, r); };
                    const bool point = pi.type == ai::Param::Place && isPoint(v);
                    if (pi.type != ai::Param::Units && pi.type != ai::Param::Players && pi.type != ai::Param::IdleOptions && !point) act.step = [this, list, index, p](int by) { stepValue(list, index, p, by); };
                    std::string dat = datOf(pi.type);
                    if (pi.type == ai::Param::Units && more.empty() && (v < 229 || v > 232)) dat = "units";
                    if (!dat.empty()) act.menu = [this, dat, v](draw::Point at) { entryMenu(at, dat, int(v)); };
                    if (pi.type == ai::Param::IdleOptions) {
                        std::vector<ai::IdleCondition> conditions;
                        uint32_t self = 0;
                        const bool readable = ai::idleConditions(more, conditions, self);
                        putChip(aiIdleOptions(v), tr(L"Options"), std::move(act));
                        if (readable) idleChips(putWord, putChip, list, index, p, conditions, self);
                    } else if (point) {
                        putChip(tr(L"Map point"), tip, std::move(act));
                        for (int k = 0; k < 2; ++k) {
                            const long long now = k ? v >> 16 : v & 0xFFFF;
                            modset::Shown px;
                            px.by = 32;
                            const auto set = [this, list, index, p, v, k, what = trigLabelText(pi.name)](long long n, const std::string& wheel) {
                                setValue(list, index, p, what, k ? (v & 0xFFFF) | uint32_t(n) << 16 : (v & 0xFFFF0000u) | uint32_t(n), {}, wheel);
                            };
                            putChip(std::to_wstring(now), k ? L"y (px)" : L"x (px)",
                                    {[this, set, px, now, k](draw::Rect r) {
                                         if (const auto n = typeNumber(k ? L"y (px)" : L"x (px)", px, now, 0, std::max(8192LL, now), r)) set(*n, "");
                                     },
                                     [this, set, now, list, index, p, k](int by) {
                                         if (const long long n = std::clamp(now + by * 32, 0LL, std::max(8192LL, now)); n != now) set(n, wheelKey(list, index, p) + (k ? "y" : "x"));
                                     }});
                        }
                    } else {
                        putChip(aiValueText(pi, v, more), tip, std::move(act));
                    }
                }
                continue;
            }
            word += s[i++];
        }
        flush();
        return y + lineH - y0;
    }

    void paintList(draw::Canvas& c, ai::Doc& d, std::vector<ai::Node>& l, const ListPath& path, int x, int w, int& y, bool dimAll) {
        const int padY = blockrows::pad();
        const bool several = chosen().size() > 1;
        for (int i = 0; i < int(l.size()); ++i) {
            ai::Node& n = l[size_t(i)];
            slots_.push_back({path, i, y, x, w});
            const bool on = isOn({path, i}), focused = sel_.index == i && sel_.list == path;
            const bool moving = drag_.dragging() && on;
            const bool dim = dimAll || !n.enabled || moving;
            const ai::KindInfo& ki = ai::kindInfo(n.kind);
            const bool container = !ki.lists.empty();
            const int textX = x + blockrows::textX();
            // (measured: the sentence's height, then the block and the text)
            if (row_ == rowH_.size()) rowH_.push_back(0);
            int& h = rowH_[row_++];
            const bool wanted = focused || (next_.index == i && next_.list == path);  // (its values are needed, also out of view)
            const bool shows = wanted || !h || (y < viewH_ && y + h + 2 * padY > 0);
            if (shows) {
                const size_t hitsBefore = hits_.size();
                h = sentence(c, n, path, i, textX, -10000, w - scale(120), dim);
                hits_.resize(hitsBefore);
            }
            const draw::Rect head{x, y, x + w, y + h + 2 * padY};
            if (wanted || (y < viewH_ && head.bottom > 0)) {
                const bool rowHot = hot(head);
                blockrows::drawFace(c, blockrows::toRect(head), {on, rowHot, moving, dim, false, container, false, container ? kTrigAmber : kTrigBlue});
                // (the row: a click selects it, a drag moves it; its values are hits of their own, over it)
                hits_.push_back({head, nullptr, L"", true, path, i, nullptr, [this, path, i](draw::Point at) { blockMenu(path, i, at); }});
                if (focused && showSel_) {
                    showSel_ = false;
                    if (head.top < 0 || head.bottom > viewH_) scroll_ = std::max(0, scroll_ + head.top - viewH_ / 3), invalidate();
                }
                sentence(c, n, path, i, textX, y + padY, w - scale(120), dim);
                if ((rowHot || (on && !several)) && !drag_.dragging()) {
                    const kitpaint::Ico glyphs[3] = {UiIcon::Power, UiIcon::Duplicate, UiIcon::Delete};
                    const std::wstring tips[3] = {blockrows::tipToggle(!n.enabled), blockrows::tipDuplicate(), blockrows::tipDelete()};
                    const kitpaint::Tone tones[3] = {kitpaint::Tone::Quiet, kitpaint::Tone::Normal, kitpaint::Tone::Danger};
                    const draw::Rect line = blockrows::actionLine(blockrows::toRect(head));
                    for (int k = 0; k < 3; ++k) {
                        const draw::Rect br = kitpaint::rowActionRect(line, k, 3);
                        kitpaint::drawIconFace(c, br, glyphs[k], tones[k], k == 0 && !n.enabled, hot(br));
                        hits_.push_back({br, [this, path, i, k] {
                                             if (!isOn({path, i})) selectBlock({path, i});
                                             if (k == 0) toggleChosen();
                                             else if (k == 1) duplicateSelected();
                                             else removeSelected();
                                         },
                                         tips[k], false, path, i});
                    }
                }
            }
            y = head.bottom + blockrows::gap();
            if (container) {
                const int ix = x + blockrows::listX(), iw = w - blockrows::listX();
                for (size_t li = 0; li < n.lists.size() && li < ki.lists.size(); ++li) {
                    if (ki.lists.size() > 1) {
                        c.text({ix, y, ix + iw, y + blockrows::labelH()}, tr(widen(ki.lists[li]).c_str()), std::string(ki.lists[li]) == "Else" ? trigElseLabel() : kGood, draw::kLeft | draw::kMiddle);
                        y += blockrows::labelH() + scale(gDock.triggersCompact ? 0 : 2);
                    }
                    ListPath sub = path;
                    sub.push_back(i), sub.push_back(int(li));
                    paintList(c, d, n.lists[li], sub, ix, iw, y, dim);
                }
                blockrows::drawListLine(c, x, head.bottom, y - blockrows::listGap(), on);
            }
            y += blockrows::listGap();
        }
        slots_.push_back({path, int(l.size()), y, x, w});
        const draw::Rect add{x, y, x + w, y + blockrows::addH()};
        kitpaint::drawAddRowFace(c, add, tr(L"Add block"), hot(add));
        hit(add, [this, path, add] { addBlock(path, add); });
        y += blockrows::addH() + blockrows::addGap();
    }

    // Under the blocks: what the selected block does, and the room in the file.
    void paintInfo(draw::Canvas& c, draw::Rect r) {
        c.fill(r, kPanel);
        c.fill({r.left, r.top, r.right, r.top + 1}, kBorder);
        ai::Doc* d = doc();
        ai::Node* n = d && sel_.index >= 0 ? nodeIn(*d, sel_.list, sel_.index) : nullptr;
        const int x = r.left + scale(24);
        if (!n) {
            c.text({x, r.top + scale(10), r.right - scale(12), r.top + scale(34)}, gAi.mod ? tr(L"Select a block to see its description") : gAi.map ? tr(L"Select a block to see what it does. Save puts the scripts into the map.") : tr(L"Select a block to see what it does. Build puts the scripts into the map."), kDim,
                   draw::kLeft | draw::kMiddle);
            return;
        }
        std::wstring title, help;
        std::string key, anchor;  // (its help: ai::blockDoc's key, and its place on the help page)
        if (n->kind == ai::Node::Kind::Command) {
            const ai::CommandInfo* ci = ai::command(n->op);
            title = ci ? widen(ci->name) : L"?";
            help = ci ? aiText(ci->help) : L"";
            if (ci) key = anchor = ci->name;
            if (ci && ci->location) help += tr(L" Needs Run AI script at location.");
        } else if (n->kind == ai::Node::Kind::If) {
            const ai::CommandInfo* ci = ai::command(n->op);
            title = tr(L"If (") + (ci ? widen(ci->name) : L"?") + L")";
            help = aiText(ai::kindInfo(n->kind).help);
            key = "if", anchor = ci ? ci->name : "block-if";
        } else {
            title = aiText(ai::kindInfo(n->kind).title);
            help = aiText(ai::kindInfo(n->kind).help);
            key = ai::kindInfo(n->kind).key, anchor = "block-" + key;
        }
        if (const ai::BlockDoc* bd = ai::blockDoc(key)) {
            if (*bd->does) help = aiText(bd->does);
            if (*bd->waits) help += std::wstring(L"\n") + tr(L"Waits: ") + aiText(bd->waits);
            if (*bd->watch) help += std::wstring(L"\n") + tr(L"Watch out: ") + aiText(bd->watch);
        }
        for (char& ch : anchor) ch = ch == '_' ? '-' : ch;
        const int tw = c.measure(title);
        c.text({x, r.top + scale(10), r.right - scale(12), r.top + scale(32)}, title, kText, draw::kLeft | draw::kMiddle);
        if (gAiShowHelp) {  // (the block's section of the help page)
            const draw::Rect hr{x + tw + scale(12), r.top + scale(10), x + tw + scale(12) + c.measure(tr(L"Help")) + scale(8), r.top + scale(32)};
            c.text(hr, tr(L"Help"), hot(hr) ? kText : kTrigBlue, draw::kLeft | draw::kMiddle);
            hit(hr, [anchor] { gAiShowHelp("ai-script-blocks#" + anchor); }, tr(L"Open this block's help"));
        }
        c.text({x, r.top + scale(36), r.right - scale(24), r.bottom - scale(8)}, help, kDim, draw::kLeft | draw::kWrap);
    }
};
