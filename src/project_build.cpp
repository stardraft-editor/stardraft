#include "stardraft/project_build.h"

#include <algorithm>
#include <fstream>
#include <functional>
#include <map>
#include <set>

#include "stardraft/ai_blocks.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/dat_checks.h"
#include "stardraft/dat_edit.h"
#include "stardraft/drawing.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/locations.h"
#include "stardraft/msqc.h"
#include "stardraft/player_colors.h"
#include "stardraft/sprites.h"
#include "stardraft/units.h"
#include "text_util.h"

namespace stardraft {

namespace {

// The .dat files of the project's edits (dat/<name>.dat) and the extras' files (dat/*.json).
std::filesystem::path extrasFileOf(const EudProject& pr, const char* name) { return pr.folder() / "dat" / name; }

const DatTable* tableNamed(const std::vector<std::unique_ptr<DatTable>>& tables, const char* name) {
    for (size_t i = 0; i < tables.size() && i < DatSchema::all().size(); ++i)
        if (DatSchema::all()[i].name == name) return tables[i].get();
    return nullptr;
}

// The game's tables with the project's edits on top (the Data workspace's load). A game table that does not load is null;
// `error` gets the first such error.
std::vector<std::unique_ptr<DatTable>> loadProjectTables(const GameData& data, const EudProject& pr, std::string& error) {
    std::vector<std::unique_ptr<DatTable>> out;
    std::string first;
    for (const DatSchema& sc : DatSchema::all()) {
        auto t = std::make_unique<DatTable>();
        std::string err;
        if (!t->load(data, sc, err)) {
            if (first.empty()) first = err;
            t.reset();
        } else if (!t->loadEdits(pr.datFile(sc.name), err)) {
            if (first.empty()) first = err;
        }
        out.push_back(std::move(t));
    }
    error = first;
    return out;
}

// The triggers as the build has them: the editor's (when given and loaded), else the file's (`report.triggersFromFile`).
bool writeTriggerCode(EudProject& pr, const Editor& ed, const ProjectMedia& media, const TriggerSet* inMemory, const ButtonSets* openButtons, BuildReport& report, std::string& err) {
    // The set lives in the report: the code's lines point into its nodes, so it is generated from here and never copied
    // afterwards (the editor's code map reads those pointers, with this set).
    TriggerSet& set = report.triggerSet;
    set = TriggerSet{};
    if (inMemory && !inMemory->loadFailed) set = *inMemory;
    else if (!set.load(triggersFileOf(pr), err)) return err += ". Repair the file, then build again.", false;
    else report.triggersFromFile = true;
    bool any = false;
    std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        any |= n.kind == TriggerNode::Kind::Trigger || n.kind == TriggerNode::Kind::Variable;
        for (const auto& c : n.children) walk(c);
    };
    for (const auto& r : set.roots) walk(r);
    // The [MSQC] section: the lines for the keys, buttons and chat the triggers read; lines written by hand stay.
    auto setInputs = [&](const std::string& code) {
        const std::vector<std::string> lines = msqcSection(pr.sectionLines("MSQC"), code);
        // The [chatEvent] section is the triggers' when its address is sd_chat. One written by hand, or
        // from an imported project, stays; the plugin has one address for all its lines, so the two cannot be together.
        auto chat = triggerChatLines(code);
        const auto hadChat = pr.sectionLines("chatEvent");
        const bool ownChat = !hadChat.empty() && std::find(hadChat.begin(), hadChat.end(), "__addr__ : sd_chat") == hadChat.end();
        if (ownChat && !chat.empty())
            return err = "Build stopped: the project has its own [chatEvent] lines, and the triggers have chat blocks. Only one of them can read the chat. Remove the lines or the blocks, then build again.", false;
        if (ownChat) chat = hadChat;
        if (lines == pr.sectionLines("MSQC") && chat == hadChat) return true;
        pr.setSectionLines("MSQC", lines);
        pr.setSectionLines("chatEvent", chat);
        return pr.save(err);
    };
    if (!any) return pr.writeGeneratedScript("sdmore.py", "", err) && pr.writeGeneratedScript("triggers.eps", "", err) && setInputs("");
    std::vector<TriggerIssue> issues;
    std::vector<TriggerCodeLine> lines;
    ButtonSets buttons;
    if (!openButtons && !buttons.loadEdits(extrasFileOf(pr, "buttons.json"), err)) return false;
    TriggerMapInfo info = projectTriggerMapInfo(ed, pr, media);
    applyProjectUnitFlags(info, ed.gameData(), pr.datFile("units"));
    const std::string code = set.generate(info, issues, TriggerBuildOptions{pr.debugBuild(), pr.turbo(), (openButtons ? *openButtons : buttons).gameOrder(), kDrawPixels, pr.unlimiter(), pr.ownScripts()}, &lines);
    report.codeGenerated = true;
    report.triggerLines = lines;  // (the caller keeps the code map: a euddraft error in a line selects its block)
    int errors = 0;
    for (const auto& i : issues)
        if (i.level == TriggerIssue::Level::Error) {
            ++errors;
            report.triggerErrors.push_back("Trigger \"" + set.nameOf(i.node) + "\": " + i.message);
        }
    if (errors) {
        err = std::to_string(errors) + " problem(s) in the triggers (see the log; they are marked red in the Triggers workspace)";
        return false;
    }
    // With sprites of their own, a trigger cannot tell a dead unit by its sprite: this tells euddraft's loops over units.
    const bool more = code.find("function sd_moreCycle(") != std::string::npos;
    return pr.writeGeneratedScript("sdmore.py", more ? "# Generated by StarDraft: units get more sprites (triggers.eps, sd_moreCycle).\nfrom eudplib.eudlib.utilf.unlimiterflag import _turnUnlimiterOn\n\n_turnUnlimiterOn()\n" : "", err) &&
           pr.writeGeneratedScript("triggers.eps", code, err) && setInputs(code);
}

// The extras (strings, requirements, buttons, unit looks): their edits saved, and their code written.
bool writeExtrasEdits(EudProject& pr, const GameData& data, const BuildOpen& open, std::string& err) {
    StatTxt strings;
    Requirements reqs;
    ButtonSets buttons;
    UnitLooks looks;
    const bool given = open.strings && open.reqs && open.buttons && open.looks;
    if (!given) {
        if (!strings.load(data, err) || !strings.loadEdits(extrasFileOf(pr, "strings.json"), err) || !reqs.loadEdits(extrasFileOf(pr, "requirements.json"), err) ||
            !buttons.loadEdits(extrasFileOf(pr, "buttons.json"), err) || !looks.loadEdits(extrasFileOf(pr, "unit_display.json"), err))
            return false;
    }
    const StatTxt& s = given ? *open.strings : strings;
    const Requirements& r = given ? *open.reqs : reqs;
    const ButtonSets& b = given ? *open.buttons : buttons;
    const UnitLooks& lk = given ? *open.looks : looks;
    if (!s.saveEdits(extrasFileOf(pr, "strings.json"), err) || !r.saveEdits(extrasFileOf(pr, "requirements.json"), err) ||
        !b.saveEdits(extrasFileOf(pr, "buttons.json"), err) || !lk.saveEdits(extrasFileOf(pr, "unit_display.json"), err))
        return false;
    const std::string sCode = s.editsScript(err);
    if (!err.empty()) return false;
    const std::string rCode = r.editsScript(err);
    if (!err.empty()) return false;
    return pr.writeGeneratedScript("strings.eps", sCode, err) && pr.writeGeneratedScript("requirements.eps", rCode, err) &&
           pr.writeGeneratedScript("buttons.eps", b.editsScript(), err) && pr.writeGeneratedScript("unit_display.eps", lk.editsScript(), err);
}

// The project's AI scripts (aiscripts.json, the AI scripts workspace): generated/aiscript.bin, the game's aiscript.bin
// with the project's scripts, and the dataDumper line that copies it over the game's when the map starts. No scripts:
// no file and no line.
bool writeAiScripts(EudProject& pr, const Editor& ed, const GameData& data, std::string& err) {
    aiscript::Project p;
    if (!p.load(aiScriptsFileOf(pr), err)) return false;
    p.used = gameAiScriptsRun(pr, ed);
    const std::string rel = "generated/aiscript.bin";
    std::vector<std::string> lines;
    for (const std::string& l : pr.sectionLines("dataDumper"))
        if (l.rfind(rel, 0) != 0) lines.push_back(l);
    const std::filesystem::path out = pr.folder() / "generated" / "aiscript.bin";
    std::error_code ec;
    if (p.scripts.empty()) {
        std::filesystem::remove(out, ec);
        pr.setPlugin("dataDumper", !lines.empty(), lines);
        return true;
    }
    Bytes game, bin;
    if (!data.readFile("scripts\\aiscript.bin", game, err)) return err = "AI scripts: cannot read the game's aiscript.bin: " + err, false;
    if (!aiscript::buildProject(p, game, bin, err)) {
        if (aiscript::isRoomProblem(err)) err += ". Make a script shorter or delete one";
        return err = "AI scripts: " + err, false;
    }
    std::filesystem::create_directories(out.parent_path(), ec);
    std::ofstream f(out, std::ios::binary);
    if (!f.write(reinterpret_cast<const char*>(bin.data()), std::streamsize(bin.size()))) return err = "AI scripts: cannot write " + rel, false;
    lines.push_back(aiscript::dataDumperLine(rel));
    pr.setPlugin("dataDumper", true, lines);
    return true;
}

// The player colors (generated/player_colors.py), after the triggers' and the pictures' code.
bool writePlayerColors(EudProject& pr, const Editor& ed, const std::map<int, uint32_t>& pictures, BuildReport& report, std::string& err) {
    const std::filesystem::path gen = pr.folder() / "generated";
    bool triggers = false;
    if (std::ifstream in{gen / "triggers.eps", std::ios::binary}) triggers = changesPlayerColors({std::istreambuf_iterator<char>(in), {}});
    std::vector<std::string> notes;
    const std::string code = playerColorCode(ed, triggers, pictures, notes);
    report.datNotes.insert(report.datNotes.end(), notes.begin(), notes.end());
    return pr.writeGeneratedScript("player_colors.py", code, err);
}

}  // namespace

std::filesystem::path aiScriptsFileOf(const EudProject& pr) { return pr.folder() / "aiscripts.json"; }

std::vector<std::string> gameAiScriptsRun(const EudProject& pr, const Editor& ed) {
    std::set<std::string> ids;
    // (epScript: a game script's name in quotes, as RunAIScript("Set Player to Enemy") has it)
    const auto code = [&](const std::string& text) {
        if (text.find("RunAIScript") == std::string::npos) return;
        for (size_t at = text.find('"'); at != std::string::npos; at = text.find('"', at + 1)) {
            const size_t e = text.find('"', at + 1);
            if (e == std::string::npos) break;
            const std::string s = text.substr(at + 1, e - at - 1), id = aiscript::gameScriptId(s);
            if (id != s) ids.insert(id);
            at = e;
        }
    };
    // (the classic triggers: the action stores the script's 4 characters)
    for (const ClassicTrigger& t : ed.classicTriggers().triggers)
        for (const ClassicAction& a : t.actions)
            if ((a.type == 15 || a.type == 16) && a.number) {
                std::string id(4, ' ');
                for (int i = 0; i < 4; ++i) id[size_t(i)] = char((a.number >> (8 * i)) & 0xFF);
                ids.insert(id);
            }
    // (the project's triggers: a game script by its name)
    TriggerSet set;
    std::string err;
    if (set.load(triggersFileOf(pr), err)) {
        std::function<void(const std::vector<TriggerCall>&)> calls = [&](const std::vector<TriggerCall>& l) {
            for (const TriggerCall& c : l) {
                if ((c.def == "act.ai" || c.def == "act.aiat") && !c.args.empty()) ids.insert(aiscript::gameScriptId(c.args[0]));
                if (c.def == "act.raw" || c.def == "cond.raw")
                    for (const std::string& a : c.args) code(a);
                for (const auto& sub : c.lists) calls(sub);
            }
        };
        std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
            if (n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Code) code(n.variable.initial);
            calls(n.conditions), calls(n.actions);
            for (const TriggerNode& ch : n.children) walk(ch);
        };
        for (const TriggerNode& r : set.roots) walk(r);
    }
    // (the project's own code)
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(pr.folder(), ec), end; !ec && it != end; it.increment(ec)) {
        const std::filesystem::path& f = it->path();
        if (f.extension() != ".eps" && f.extension() != ".py") continue;
        if (f.lexically_normal() == (pr.folder() / "generated" / "triggers.eps").lexically_normal()) continue;
        std::ifstream in(f, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        code(text);
    }
    // (an id of the project's own here does no harm: the project's script takes the place of a game script with it)
    return {ids.begin(), ids.end()};
}

namespace {

// The .dat edits: every table's edits saved, and generated/<name>.eps written for each that has some; then the extras.
bool writeDatEdits(EudProject& pr, const Editor& ed, const GameData& data, const BuildOpen& open, BuildReport& report, std::string& err) {
    std::vector<std::unique_ptr<DatTable>> loaded;
    const std::vector<std::unique_ptr<DatTable>>* tables = open.tables;
    if (!tables) {
        std::string first;
        loaded = loadProjectTables(data, pr, first);
        tables = &loaded;
    }
    std::vector<const DatTable*> list;
    std::vector<std::unique_ptr<DatTable>> retried;
    for (size_t i = 0; i < tables->size(); ++i) {
        const DatTable* t = (*tables)[i].get();
        if (!t) {
            // The game table did not load. Without project edits for it, nothing is lost; with edits, the build stops
            // when it still does not load, as it would drop them.
            const DatSchema& sc = DatSchema::all()[i];
            std::error_code ec;
            if (!std::filesystem::exists(pr.datFile(sc.name), ec)) continue;
            auto r = std::make_unique<DatTable>();
            if (!r->load(data, sc, err) || !r->loadEdits(pr.datFile(sc.name), err)) return false;
            t = retried.emplace_back(std::move(r)).get();
        } else if (!t->saveEdits(pr.datFile(t->schema().name), err)) {
            return false;
        }
        for (std::string& m : t->editNotes()) report.datNotes.push_back(std::move(m));
        list.push_back(t);
    }
    std::vector<std::string> names;
    for (uint16_t i = 0; i < ed.unitTypes().size(); ++i) names.push_back(ed.unitTypes()[i].name);
    const std::vector<DatProblem> problems = datProblems(data, list);  // (DAT-122)
    for (std::string& m : datProblemNotes(problems, true, names)) report.datNotes.push_back(std::move(m));
    report.datWarnings = datProblemNotes(problems, false, names);
    return pr.writeGenerated(list, err) && writeExtrasEdits(pr, data, open, err);
}

// The new graphics of the preplaced units: the game's sprites and units with the project's edits on top.
bool projectGraphics(const GameData& data, const BuildOpen& open, const EudProject& pr, UnitSprites& game, UnitSprites& edited, std::string& err) {
    if (!game.load(data, err) || !edited.load(data, err)) return false;
    std::vector<std::unique_ptr<DatTable>> loaded;
    const std::vector<std::unique_ptr<DatTable>>* tables = open.tables;
    if (!tables) {
        std::string first;
        loaded = loadProjectTables(data, pr, first);
        tables = &loaded;
    }
    const DatTable* units = tableNamed(*tables, "units");
    const DatTable* flingy = tableNamed(*tables, "flingy");
    const DatTable* sprites = tableNamed(*tables, "sprites");
    const DatTable* images = tableNamed(*tables, "images");
    if (sprites && images) edited.applyEdits(sprites->bytes(), images->bytes());
    if (units && flingy) edited.applyUnitEdits(units->bytes(), flingy->bytes());
    return true;
}

// The remake code: the plan for the project's units (EudProject::planRemake), its counts, and the units the code makes.
bool writeRemakeCode(EudProject& pr, Editor& ed, const GameData& data, const BuildOpen& open, BuildReport& report, std::string& err) {
    EudProject::RemakePlan plan;
    report.remakeOn = pr.remakeUnits();
    if (pr.remakeUnits()) {
        const auto& types = ed.unitTypes();
        const auto& units = ed.units();
        report.freeProperties = freeUnitProperties(pr, ed);
        const std::vector<uint16_t> changed = projectRemakeUnitTypes(data, open, pr);
        plan = EudProject::planRemake(units, types, changed, report.freeProperties, ed.width(), ed.height());
        report.leaveOut = plan.made;
        // The game puts a unit only where it fits: a ground unit on walkable ground (a building on buildable ground), and
        // not on other ground units. Air units can be on top of each other.
        PlacementContext ctx = ed.placementContext();
        ctx.stacking = false;
        int blocked = 0;
        for (size_t i : plan.made) {
            const Unit& u = units[i];
            const UnitType& ut = types[u.type];
            if (ut.is(UnitFlag::Flyer) && !ut.is(UnitFlag::Building)) continue;
            const auto issues = checkPlacement(ctx, u, int(i));
            blocked += std::any_of(issues.begin(), issues.end(), [](PlacementIssue p) { return p != PlacementIssue::NearResources; });
        }
        report.remake = RemakeCounts{int(plan.made.size()), plan.loaded, plan.linked, plan.noProperty, plan.codeUnit, plan.edge, blocked};
    }
    return pr.writeRemakeCode(plan, err);
}

}  // namespace

std::vector<int> pictureColorPlayers(const Editor& ed, bool effects) {
    std::array<bool, 8> used{};
    for (const auto& u : ed.units())
        if (u.owner < 8) used[u.owner] = true;
    std::vector<int> out;
    for (int p = 7; p >= 0; --p) {
        const auto c = ed.player(p).controller;
        if (effects && c != Editor::Controller::Human && c != Editor::Controller::Computer) {  // (the last one: triggerEffectPlayer)
            effects = false;
            continue;
        }
        const bool empty = c == Editor::Controller::Inactive || c == Editor::Controller::Unused || c == Editor::Controller::Closed;
        if (empty && !used[size_t(p)]) out.push_back(p);
    }
    return out;
}

bool writePictureCode(const EudProject& pr, const Editor& ed, const ProjectMedia& media, const TriggerSet& triggers, std::map<int, uint32_t>& colors, std::string& error) {
    colors.clear();
    const std::filesystem::path gen = pr.folder() / "generated", code = gen / "sdpictures.eps";
    std::error_code ec;
    const std::shared_ptr<const DrawArt> art = drawArt(ed.gameData());
    const TriggerMapInfo map = projectTriggerMapInfo(ed, pr, media);
    const DrawPlan drawings = mapDrawPlan(triggers, art.get(), kDrawPixels, map.drawPictures, int(map.units.size()), pr.unlimiter(), pr.ownScripts());
    if (!drawings.empty() && (art->icons.empty() || art->fonts.empty())) return error = "Could not read the icons and fonts of the game for the elements", false;
    if (drawings.empty()) std::filesystem::remove(gen / "sddraw.eps", ec);
    if (media.pictures.empty() && drawings.empty()) return std::filesystem::remove(code, ec), true;
    std::function<bool(const TriggerNode&)> effect = [&](const TriggerNode& n) {
        return (n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Effect) || std::any_of(n.children.begin(), n.children.end(), effect);
    };
    const std::vector<int> players = pictureColorPlayers(ed, std::any_of(triggers.roots.begin(), triggers.roots.end(), effect));
    std::vector<EffectPicture> dots(media.pictures.size());
    std::vector<uint32_t> all, given;
    size_t count = 0;
    for (size_t i = 0; i < dots.size(); ++i) {
        const ProjectPicture& p = media.pictures[i];
        std::string why;
        if (!mediaFileSafe(p.file, "pictures")) return error = "Could not use the picture \"" + p.name + "\": its file is not in the folder pictures", false;
        if (!readPictureDots(pr.folder(), p, dots[i], why)) return error = "The picture \"" + p.name + "\" is not ready. Open it on the Elements tab", false;
        if (!drawings.fixedPictures.count(p.name)) count += dots[i].dots.size();
        if (!dots[i].colors.empty() && players.empty())
            return error = "The picture \"" + p.name + "\" needs a player color, and the map uses all players. Open it on the Elements tab", false;
        all.insert(all.end(), dots[i].colors.begin(), dots[i].colors.end());
    }
    if (count + size_t(drawings.pixels()) > size_t(kEffectPictureDots) && !drawings.empty())
        return error = "The elements need " + std::to_string(count + size_t(drawings.pixels())) + " sprites. They can have " + std::to_string(kEffectPictureDots) +
                       ". Give the pictures fewer dots, or let menus share their sprites on the Elements tab", false;
    if (count > size_t(kEffectPictureDots))
        return error = "The pictures have " + std::to_string(count) + " dots together. A map has room for " + std::to_string(kEffectPictureDots) + ". Give them fewer dots on the Elements tab", false;
    if (count + ed.units().size() > size_t(kEffectSprites))
        return error = "The pictures have " + std::to_string(count) + " dots together and the map has " + std::to_string(ed.units().size()) + " units. The game has " + std::to_string(kEffectSprites) +
                       " sprites for all of them. Give the pictures fewer dots on the Elements tab", false;
    const std::vector<int> slots = effectPictureColorSlots(all, players, given);
    std::map<std::string, std::vector<std::array<int, 2>>> places;  // where the triggers show each picture
    const std::function<void(const std::vector<TriggerCall>&)> shows = [&](const std::vector<TriggerCall>& list) {
        for (const TriggerCall& c : list) {
            if (c.enabled && c.def == "act.pictureshow" && c.args.size() > 1) {
                const int at = std::atoi(c.args[1].c_str()) - 1;
                if (at >= 0 && at < int(ed.locations().size())) {
                    const Rect r = ed.locationRect(at);
                    places[c.args[0]].push_back({(r.left + r.right) / 2, (r.top + r.bottom) / 2});
                }
            }
            for (const auto& l : c.lists) shows(l);
        }
    };
    const std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        if (!n.enabled) return;
        shows(n.actions);
        for (const TriggerNode& c : n.children) walk(c);
    };
    for (const TriggerNode& r : triggers.roots) walk(r);
    for (const auto& [name, p] : triggers.picturePlaces) places[name].push_back({p.x, p.y});
    std::vector<EffectPictureUse> uses;
    size_t at = 0;
    for (size_t i = 0; i < dots.size(); ++i) {
        uses.push_back({&dots[i], media.pictures[i].name, {slots.begin() + std::ptrdiff_t(at), slots.begin() + std::ptrdiff_t(at + dots[i].colors.size())}, media.pictures[i].settings.pixels, places[media.pictures[i].name], drawings.fixedPictures.count(media.pictures[i].name) != 0});
        at += dots[i].colors.size();
    }
    const auto put = [&](const std::filesystem::path& f, const std::string& text) {
        std::filesystem::create_directories(gen, ec);
        std::ofstream o(f, std::ios::binary);
        o << text;
        o.close();
        return bool(o) || (error = "Could not write " + text::ofPath(f), false);
    };
    for (size_t i = 0; i < given.size(); ++i) colors[players[i]] = given[i];
    if (!drawings.empty() && !put(gen / "sddraw.eps", drawCode(drawings, *art, pr.drawErrors() || pr.debugMode()))) return false;
    return put(code, effectPictureCode(uses, triggerEffectPlayer(triggerMapInfo(ed)), drawPool(drawings), drawFixed(drawings, *art, triggers.variables()), ed.width() * 32, ed.height() * 32, drawings.more));
}

const std::vector<std::string>& gameSoundFiles(const GameData& data) {
    static std::map<const GameData*, std::vector<std::string>> lists;  // (each game data's: a mod's map has the mod's)
    auto [found, fresh] = lists.try_emplace(&data);
    std::vector<std::string>& out = found->second;
    if (fresh) {
        for (const auto& n : data.listFiles()) {
            std::string lower = n;
            std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
            if (lower.size() > 10 && lower.rfind("sound\\", 0) == 0 && (lower.ends_with(".wav") || lower.ends_with(".ogg"))) out.push_back(n);
        }
        std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
            return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](unsigned char x, unsigned char y) { return std::tolower(x) < std::tolower(y); });
        });
    }
    if (out.empty()) {  // (no game data yet: look again next time)
        lists.erase(found);
        static const std::vector<std::string> none;
        return none;
    }
    return out;
}

// How many frames an image has (the first number of its .grp); 0: not known. `grp`: the image's GRP number in the project
// (0: the game's). Read once for each game data.
static int gameImageFrames(const GameData& data, int image, uint32_t grp = 0) {
    static uint64_t of = 0;
    static std::map<int, int> known;
    static Bytes dat, tbl;
    std::string error;
    if (of != data.generation()) {
        known.clear(), dat.clear(), tbl.clear();
        data.readFile("arr\\images.dat", dat, error), data.readFile("arr\\images.tbl", tbl, error);
        of = data.generation();
    }
    const auto word = [](const Bytes& b, size_t at) { return at + 2 <= b.size() ? size_t(b[at] | b[at + 1] << 8) : size_t(0); };
    if (image < 0 || size_t(image) * 4 + 4 > dat.size()) return 0;
    if (!grp) grp = uint32_t(word(dat, size_t(image) * 4));  // (images.dat starts with the 32-bit GRP numbers)
    if (const auto it = known.find(int(grp)); it != known.end()) return it->second;
    int& frames = known[int(grp)];
    const size_t text = word(tbl, size_t(grp) * 2);
    std::string path = "unit\\";
    for (size_t i = text; text && i < tbl.size() && tbl[i]; ++i) path += char(tbl[i]);
    Bytes file;
    if (text && data.readFile(path, file, error)) frames = int(word(file, 0));
    return frames;
}

TriggerMapInfo triggerMapInfo(const Editor& ed) {
    TriggerMapInfo m;
    if (!ed.isOpen()) return m;
    m.known = true;
    m.locations.resize(size_t(ed.locationCount()));
    for (int i = 0; i < ed.locationCount(); ++i)
        if (ed.locationUsed(i) || i == kAnywhereLocation) m.locations[size_t(i)] = ed.locationName(i);
    for (const auto& f : ed.archiveFiles()) {
        std::string lower = f.name;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
        if (lower.size() > 4 && (lower.ends_with(".wav") || lower.ends_with(".ogg"))) m.sounds.push_back(f.name);
    }
    m.gameSounds = &gameSoundFiles(ed.gameData());
    {  // (the game's AI scripts that need a location, by name; read once for each game data)
        static uint64_t of = 0;
        static std::vector<std::string> names;
        if (of != ed.gameData().generation()) {
            names.clear();
            for (const ClassicAiScript& s : loadClassicAiScripts(ed.gameData()))
                if (s.location) names.push_back(s.name);
            of = ed.gameData().generation();
        }
        m.aiAtLocation = names;
    }
    m.drawArt = [data = &ed.gameData()] { return stardraft::drawArt(*data); };
    m.imageFrames = [data = &ed.gameData()](int image) { return gameImageFrames(*data, image); };
    m.imageTurns = [data = &ed.gameData(), of = uint64_t(-1), dat = Bytes()](int image) mutable {  // (images.dat: the bytes after the 999 GRP numbers)
        std::string error;
        if (of != data->generation()) dat.clear(), data->readFile("arr\\images.dat", dat, error), of = data->generation();
        return image >= 0 && image < 999 && size_t(3996 + image) < dat.size() && dat[size_t(3996 + image)] != 0;
    };
    for (const ClassicTrigger& t : ed.classicTriggers().triggers)  // (Leader Board: control and control at location, and their goals)
        for (const ClassicAction& a : t.actions) m.classicUnitBoards |= !t.disabled() && !(a.flags & 2) && (a.type == 17 || a.type == 18 || a.type == 33 || a.type == 34);
    m.tileBits = [&ed](bool build) {  // (walkable as the game's regions have it: more than 12 of the tile's 16 parts)
        const TerrainLayer terrain = readTerrain(ed.chk());
        const Tileset& set = ed.tileset();
        std::vector<uint32_t> bits((terrain.tiles.size() + 31) / 32);
        for (size_t i = 0; i < terrain.tiles.size(); ++i) {
            const size_t g = terrain.tiles[i] >> 4;
            if (g >= set.groups.size()) continue;
            const size_t mega = set.groups[g].megatiles[terrain.tiles[i] & 15];
            bool yes = (set.groups[g].buildability & Tileset::kUnbuildable) == 0;
            if (!build) {
                int walk = 0;
                if (mega < set.minitileFlags.size())
                    for (const uint16_t f : set.minitileFlags[mega]) walk += (f & Tileset::kWalkable) != 0;
                yes = walk > 12;
            }
            if (yes) bits[i / 32] |= 1u << (i % 32);
        }
        return bits;
    };
    for (uint16_t i = 0; i < ed.unitTypes().size(); ++i) m.unitNames.push_back(ed.unitTypes()[i].name);
    // Create units makes only a type with "Unit Listing & Palette" (2) in its Staredit Availability Flags.
    for (uint16_t i = 0; i < ed.unitTypes().size(); ++i) m.unitNotMade.push_back((ed.unitTypes()[i].availability & UnitAvail::Palette) == 0);
    for (const auto& u : ed.units()) m.units.push_back({u.serial, u.type, u.owner, u.x, u.y});
    for (int p = 0; p < 8; ++p) {
        const auto pl = ed.player(p);
        m.playerForce[p] = pl.force;
        m.playerActive[p] = pl.controller == Editor::Controller::Human || pl.controller == Editor::Controller::Computer;
    }
    return m;
}

void applyProjectUnitFlags(TriggerMapInfo& m, const GameData& data, const std::filesystem::path& unitsDat) {
    const DatSchema* schema = DatSchema::find("units");
    DatTable table;
    std::string error;
    if (!schema || !table.load(data, *schema, error) || !table.loadEdits(unitsDat, error)) return;
    const DatField* avail = table.field("Staredit Availability Flags");
    if (avail)
        for (size_t i = 0; i < m.unitNotMade.size(); ++i) m.unitNotMade[i] = (table.value(*avail, int(i)) & UnitAvail::Palette) == 0;
    const DatField* flags = table.field("Special Ability Flags");
    const DatField* hp = table.field("Hit Points");
    if (!flags || !hp) return;
    m.buildingHp.assign(m.unitNames.size(), 0);
    for (size_t i = 0; i < m.buildingHp.size(); ++i)  // (flag 1: a building; the hit points in 1/256)
        if (table.value(*flags, int(i)) & 1) m.buildingHp[i] = table.value(*hp, int(i)) >> 8;
}

TriggerMapInfo triggerMapInfo(const Editor& ed, const ProjectMedia& media) {
    TriggerMapInfo m = triggerMapInfo(ed);
    for (const MusicTrack& t : media.tracks) m.musicTracks.push_back(t.name);
    for (const DotImage& d : media.images) m.dotImages.push_back(d.name);
    for (const ProjectPicture& p : media.pictures) m.pictures.push_back(p.name);
    return m;
}

// The images as the project's images.dat has them, read when an effect asks for it: an image can have another .grp there.
void applyProjectImages(TriggerMapInfo& info, const GameData& data, const std::filesystem::path& imagesDat) {
    const auto images = std::make_shared<std::unique_ptr<DatTable>>();
    const auto read = [data = &data, file = imagesDat, images]() -> DatTable& {
        std::unique_ptr<DatTable>& table = *images;
        if (!table) {
            table = std::make_unique<DatTable>();
            const DatSchema* schema = DatSchema::find("images");
            std::string error;
            if (!schema || !table->load(*data, *schema, error) || !table->loadEdits(file, error)) *table = DatTable();
        }
        return *table;
    };
    info.imageFrames = [data = &data, read](int image) {
        DatTable& table = read();
        const DatField* grp = table.bytes().empty() ? nullptr : table.field("GRP File");
        return gameImageFrames(*data, image, grp && table.changed(*grp, image) ? table.value(*grp, image) : 0);
    };
    info.imageTurns = [read, game = info.imageTurns](int image) {
        DatTable& table = read();
        const DatField* turns = table.bytes().empty() ? nullptr : table.field("Gfx Turns");
        return turns && table.changed(*turns, image) ? table.value(*turns, image) != 0 : game(image);
    };
}

TriggerMapInfo projectTriggerMapInfo(const Editor& ed, const EudProject& pr, const ProjectMedia& media) {
    TriggerMapInfo info = triggerMapInfo(ed, media);
    for (const ProjectPicture& p : media.pictures) {
        EffectPicture dots;
        std::string why;
        if (!mediaFileSafe(p.file, "pictures") || !readPictureDots(pr.folder(), p, dots, why)) continue;
        info.pictureDots += int(dots.dots.size());
        info.drawPictures.push_back({p.name, int(dots.dots.size()), dots.width, dots.height, dots.frames.size() == 1});
    }
    aiscript::Project ais;  // (the project's AI scripts: Run AI script may run them)
    std::string aiErr;
    if (ais.load(aiScriptsFileOf(pr), aiErr))
        for (const aiscript::Doc& d : ais.scripts) {
            info.aiScripts.push_back(d.id);
            if ((d.flags & 1) || aiscript::usesLocation(d.body)) info.aiAtLocation.push_back(d.id);
        }
    applyProjectImages(info, ed.gameData(), pr.datFile("images"));
    if (!ais.scripts.empty()) info.aiKeep = aiscript::keepKey(ais.keep);
    return info;
}

std::filesystem::path triggersFileOf(const EudProject& pr) { return pr.folder() / "triggers.json"; }

int freeUnitProperties(const EudProject& pr, const Editor& ed) {
    int used = 0;
    if (const auto* upus = ed.chk().find("UPUS"))
        for (size_t i = 0; i < upus->data.size() && i < size_t(EudProject::kUnitProperties); ++i) used += upus->data[i] != 0;
    auto occurrences = [](const std::string& text, const char* word) {
        int n = 0;
        for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) ++n;
        return n;
    };
    std::set<std::filesystem::path> files;
    for (const std::string& s : pr.scripts()) files.insert(pr.scriptFile(s).lexically_normal());
    // The files beside each script (an import names a module in its folder), and all of the project's scripts folder.
    std::set<std::filesystem::path> folders = {pr.folder() / "scripts"};
    for (const std::filesystem::path& f : files) folders.insert(f.parent_path());
    std::error_code ec;
    auto add = [&](const std::filesystem::path& f) {
        if (f.extension() == ".eps" || f.extension() == ".py") files.insert(f.lexically_normal());
    };
    for (const std::filesystem::path& dir : folders) {
        const bool all = dir == pr.folder() / "scripts";
        if (all) {
            for (auto it = std::filesystem::recursive_directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec);
                 !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                const std::string name = it->path().filename().string();
                if (it->is_directory(ec) && (name == "__epspy__" || name == "__pycache__")) it.disable_recursion_pending();
                else add(it->path());
            }
        } else {
            for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) add(it->path());
        }
        ec.clear();
    }
    const std::filesystem::path remake = (pr.folder() / "generated" / "remake.eps").lexically_normal();
    for (const std::filesystem::path& file : files) {
        if (file == remake || (file.extension() != ".eps" && file.extension() != ".py")) continue;
        std::ifstream f(file, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        used += std::max(occurrences(text, "CreateUnitWithProperties"), occurrences(text, "UnitProperty("));
    }
    return std::max(0, EudProject::kUnitProperties - used);
}

std::vector<uint16_t> projectRemakeUnitTypes(const GameData& data, const BuildOpen& open, const EudProject& pr) {
    auto game = std::make_unique<UnitSprites>();
    auto edited = std::make_unique<UnitSprites>();
    std::string err;
    if (!projectGraphics(data, open, pr, *game, *edited, err)) return {};
    return UnitSprites::changedUnitGraphics(*game, *edited);
}

bool prepareBuild(EudProject& pr, Editor& ed, const GameData& data, const BuildOpen& open, BuildReport& report, std::string& error) {
    report = BuildReport{};
    if (ed.isProtectedMap()) return error = "The project's map is protected: StarDraft does not build it", report.failedStep = "map", false;
    ProjectMedia media;
    if (!media.load(mediaFileOf(pr), error) || !writeMediaCode(pr, media, report.media, error)) return report.failedStep = "media", false;
    if (!writeTriggerCode(pr, ed, media, open.triggers, open.strings && open.reqs && open.buttons && open.looks ? open.buttons : nullptr, report, error)) return report.failedStep = "triggers", false;
    std::map<int, uint32_t> pictureColors;
    if (!writePictureCode(pr, ed, media, report.triggerSet, pictureColors, error)) return report.failedStep = "media", false;
    if (!writePlayerColors(pr, ed, pictureColors, report, error)) return report.failedStep = "media", false;
    if (!writeDatEdits(pr, ed, data, open, report, error)) return report.failedStep = "dat", false;
    if (!writeAiScripts(pr, ed, data, error)) return report.failedStep = "aiscripts", false;
    if (!writeRemakeCode(pr, ed, data, open, report, error)) return report.failedStep = "remake", false;
    if ((ed.modified() || ed.path() != pr.inputMap() || !ed.slotsSaved()) && !ed.save(pr.inputMap(), error)) return report.failedStep = "save", false;
    // The map that euddraft gets: the project's map without the units that the remake code makes.
    if (!pr.writeBuildMap(report.leaveOut, error)) return report.failedStep = "map", false;
    return true;
}

euddraft::BuildResult compileBuild(const EudProject& pr, const std::function<void(const std::string&)>& onLine) {
    return pr.compile({}, onLine);
}

}  // namespace stardraft
