// stardraft-cli: the map editor without a window, for scripts and agents (docs/dev/CLI.md).
//
// A map is edited in a working folder next to it (<map>.work): `open` makes it, each `apply` is one undo step in it,
// `save` writes the map, `close` removes the folder. Every command writes one JSON object on stdout.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "install.h"  // apps/common: the registry's install folders (Windows)
#include "json.h"     // src: the library's JSON reader and writer
#include "stardraft/classic_settings.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/dat_units.h"
#include "stardraft/dynamic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/ai_blocks.h"
#include "stardraft/campaign.h"
#include "stardraft/campaign_build.h"
#include "stardraft/campaign_maps.h"
#include "stardraft/eud_project.h"
#include "stardraft/euddraft.h"
#include "stardraft/project_build.h"
#include "stardraft/pathing.h"
#include "stardraft/pathing_regions.h"
#include "stardraft/game_data.h"
#include "stardraft/mod_data.h"
#include "stardraft/hd_assets.h"
#include "stardraft/isom.h"
#include "stardraft/map_file.h"
#include "stardraft/map_protection.h"
#include "stardraft/project_import.h"
#include "stardraft/map_gen.h"
#include "stardraft/terrain_gen.h"
#include "stardraft/terrain_learn.h"
#include "stardraft/remix_run.h"
#include "stardraft/settings.h"
#include "stardraft/mods/cmbw.h"  // (feedback: the plugin's install folder)
#include "mcp_system.h"
#include "pathing_repair.h"
#include "text_codec.h"
#include "http.h"
#include "build_stamp.h"  // apps/common: the build's commit
#include "cli_mcp_tools.inc"  // kMcpTools: apps/cli/mcp_tools.json (CMakeLists.txt)
#include "cli_skill.inc"  // kCliSkill: apps/cli/SKILL.md (CMakeLists.txt)

#ifndef STARDRAFT_VERSION_NAME
#define STARDRAFT_VERSION_NAME "dev"
#endif
// The map history and maps with a mod: not in the public builds yet (apps/editor/core/ids.inc devFeatures).
#if defined(STARDRAFT_PUBLIC_BUILD) && STARDRAFT_PUBLIC_BUILD
constexpr bool kDevFeatures = false;
#else
constexpr bool kDevFeatures = true;
#endif
#define MCP_USAGE \
    "  stardraft-cli mcp --workspace <folder>    the MCP server (docs/dev/agent-interface.md): only files in the folder.\n" \
    "                                            [--editor <program> | --no-editor] [--allow-build] [--install <folder>]\n"
#ifndef STARDRAFT_ISSUES_TOKEN
#define STARDRAFT_ISSUES_TOKEN ""
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace stardraft;

#include "../editor/core/install_search.inc"

namespace {

// --- Errors and output ---------------------------------------------------------------------------------------------

struct CliError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
[[noreturn]] void fail(const std::string& what) { throw CliError(what); }

Json jnum(double n) {
    Json j;
    j.type = Json::Type::Number, j.n = n;
    return j;
}
Json jbool(bool b) {
    Json j;
    j.type = Json::Type::Bool, j.b = b;
    return j;
}
// Map strings have no fixed encoding: UTF-8 stays as it is, other text is read as CP949 or Windows-1252, as the
// editor reads it.
Json jstr(const std::string& s) {
    Json j;
    j.type = Json::Type::String;
    j.s = text::narrow(text::widenLegacy(s));
    return j;
}
Json jarr() {
    Json j;
    j.type = Json::Type::Array;
    return j;
}
struct Obj {
    Json j;
    Obj() { j.type = Json::Type::Object; }
    explicit Obj(Json from) : j(std::move(from)) {}
    Obj& add(const std::string& k, Json v) {
        j.fields.push_back({k, std::move(v)});
        return *this;
    }
    Obj& add(const std::string& k, double n) { return add(k, jnum(n)); }
    Obj& add(const std::string& k, int n) { return add(k, jnum(n)); }
    Obj& add(const std::string& k, const std::string& s) { return add(k, jstr(s)); }
    Obj& add(const std::string& k, const char* s) { return add(k, jstr(s)); }
    Obj& add(const std::string& k, bool b) { return add(k, jbool(b)); }
    operator Json() const { return j; }
};
Json jrect(int l, int t, int r, int b) {
    Json a = jarr();
    for (int v : {l, t, r, b}) a.items.push_back(jnum(v));
    return a;
}

// --- Paths and files -----------------------------------------------------------------------------------------------

fs::path upath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
std::string ustr(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

Bytes readBytes(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) fail("cannot read " + ustr(p));
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
void writeBytes(const fs::path& p, const Bytes& b) {
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary);
        out.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
        if (!out) fail("cannot write " + ustr(tmp));
    }
    std::error_code ec;
    fs::rename(tmp, p, ec);
    if (ec) fail("cannot write " + ustr(p) + ": " + ec.message());
}
std::string readText(const fs::path& p) {
    const Bytes b = readBytes(p);
    return std::string(b.begin(), b.end());
}
Json parseJson(const std::string& text, const std::string& what) {
    JsonParser p{text};
    Json j = p.value();
    p.ws();
    if (!p.ok || p.i != text.size()) fail(what + " is not valid JSON (near character " + std::to_string(p.i) + ")");
    return j;
}

// --- Options ---------------------------------------------------------------------------------------------------

struct Args {
    std::string command;
    std::vector<std::string> positional;
    std::map<std::string, std::string> options;  // --name value (flags: "")
    bool has(const std::string& k) const { return options.count(k) != 0; }
    std::string get(const std::string& k, const std::string& def = {}) const {
        auto it = options.find(k);
        return it == options.end() ? def : it->second;
    }
};

// The options that take no value.
bool isFlag(const std::string& name) {
    for (const char* f : {"timing", "discard", "reopen", "force", "anyway", "all", "remove", "dry-run", "locations", "no-units", "no-sprites", "help", "gas", "text", "runner-only", "coast", "resources", "no-editor", "allow-build", "close-editor", "check"})
        if (name == f) return true;
    return false;
}

std::vector<double> numbers(const std::string& text, size_t count, const std::string& what) {
    std::vector<double> out;
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, ',')) {
        char* end = nullptr;
        const double v = std::strtod(part.c_str(), &end);
        if (part.empty() || *end || !std::isfinite(v)) fail(what + ": \"" + part + "\" is not a number");
        out.push_back(v);
    }
    if (out.size() != count) fail(what + " needs " + std::to_string(count) + " numbers separated by commas");
    return out;
}

// --- The game data -------------------------------------------------------------------------------------------------

fs::path envPath(const char* name) {
#ifdef _WIN32
    const std::wstring wname(name, name + std::strlen(name));
    wchar_t buf[32768];
    const DWORD n = GetEnvironmentVariableW(wname.c_str(), buf, DWORD(std::size(buf)));
    if (n > 0 && n < std::size(buf)) return fs::path(std::wstring(buf, n));
#else
    if (const char* v = std::getenv(name); v && *v) return fs::path(v);
#endif
    return {};
}

fs::path settingsFile() {
    if (fs::path f = envPath("STARDRAFT_SETTINGS"); !f.empty()) return f;
#if defined(_WIN32)
    if (fs::path a = envPath("APPDATA"); !a.empty()) return a / "StarDraft" / "settings.json";
#elif defined(__APPLE__)
    if (fs::path h = envPath("HOME"); !h.empty()) return h / "Library" / "Application Support" / "StarDraft" / "settings.json";
#else
    if (fs::path x = envPath("XDG_CONFIG_HOME"); !x.empty()) return x / "StarDraft" / "settings.json";
    if (fs::path h = envPath("HOME"); !h.empty()) return h / ".config" / "StarDraft" / "settings.json";
#endif
    return {};
}

// The StarCraft install, found as the editor finds it: --install, STARDRAFT_INSTALL, the editor's setting, then the
// usual folders of this system.
void openGameData(GameData& data, const std::string& given) {
    std::vector<fs::path> candidates;
    if (!given.empty()) candidates.push_back(upath(given));
    if (fs::path e = envPath("STARDRAFT_INSTALL"); !e.empty()) candidates.push_back(e);
    if (fs::path f = settingsFile(); !f.empty()) {
        Settings s(f);
        if (auto t = s.text("StarCraftFolder"); t && !t->empty()) candidates.push_back(upath(*t));
    }
    const size_t named = candidates.size();  // (the search takes a StarCraft 1.16.1 folder only when it finds no Remastered, as the editor's)
    for (const fs::path& p : platform::registryInstallFolders()) candidates.push_back(p);
#if defined(_WIN32)
    for (const fs::path& p : installCandidatesOf(InstallSystem::Windows, {})) candidates.push_back(p);
#elif defined(__APPLE__)
    for (const fs::path& p : installCandidatesOf(InstallSystem::Mac, envPath("HOME"))) candidates.push_back(p);
#else
    for (const fs::path& p : installCandidatesOf(InstallSystem::Linux, envPath("HOME"))) candidates.push_back(p);
#endif
    std::string firstError;
    std::error_code ec;
    std::vector<fs::path> classic;
    const auto opens = [&](const fs::path& t) {
        std::string err;
        if (data.open(t, err)) return true;
        if (firstError.empty()) firstError = ustr(t) + ": " + err;
        return false;
    };
    for (size_t i = 0; i < candidates.size(); ++i)
        for (const fs::path& t : installTries(candidates[i])) {
            if (!fs::is_directory(t, ec)) continue;
            if (i >= named && isClassicInstall(t)) classic.push_back(t);
            else if (opens(t)) return;
        }
    for (const fs::path& t : classic)
        if (opens(t)) return;
    fail("no StarCraft install found (give --install <folder> or set STARDRAFT_INSTALL)" +
         (firstError.empty() ? std::string() : "; " + firstError));
}

// --- The working folder --------------------------------------------------------------------------------------------

// <map>.work/work.json and steps/NNNN.chk: the map as it was opened (step 0) and after each apply. `step` is the step
// the map is at now (undo goes back, redo forward). Each step has a change number; `apply --expect` compares it.
struct Work {
    fs::path dir, source;
    struct Step {
        uint64_t change = 0;
        std::string what;
        std::optional<std::string> protection;  // Earlier steps inherit the source archive mask.
    };
    std::vector<Step> steps;
    size_t step = 0;
    uint64_t nextChange = 1, savedChange = 0;
    std::string stamp;  // the map file's size and time at open (or the last save): save refuses when it changed

    // The map file as it was opened: save takes its other files (sounds and the like) from this copy.
    fs::path sourceCopy() const { return dir / ("source" + ustr(source.extension())); }

    uint64_t change() const { return steps[step].change; }
    bool modified() const { return change() != savedChange; }
    fs::path stepFile(size_t i) const {
        char name[32];
        std::snprintf(name, sizeof name, "%04zu.chk", i);
        return dir / "steps" / name;
    }
    fs::path current() const { return stepFile(step); }

    void load() {
        const Json j = parseJson(readText(dir / "work.json"), ustr(dir / "work.json"));
        source = upath(j.str("source"));
        steps.clear();
        if (const Json* s = j.get("steps"))
            for (const Json& e : s->items) {
                Step entry{uint64_t(e.integer("change", 0)), e.str("what"), std::nullopt};
                if (e.get("protection")) entry.protection = e.str("protection");
                steps.push_back(std::move(entry));
            }
        step = size_t(j.integer("step", 0));
        nextChange = uint64_t(j.integer("next_change", 1));
        savedChange = uint64_t(j.integer("saved_change", 0));
        stamp = j.str("stamp");
        if (steps.empty() || step >= steps.size()) fail(ustr(dir / "work.json") + " is damaged");
    }
    void save() const {
        Json list = jarr();
        for (const Step& s : steps) {
            Obj entry;
            entry.add("change", double(s.change)).add("what", s.what);
            if (s.protection) entry.add("protection", *s.protection);
            list.items.push_back(entry);
        }
        const Json j = Obj()
                           .add("version", 1)
                           .add("source", ustr(source))
                           .add("step", int(step))
                           .add("next_change", double(nextChange))
                           .add("saved_change", double(savedChange))
                           .add("stamp", stamp)
                           .add("steps", list);
        const std::string t = jsonText(j) + "\n";
        writeBytes(dir / "work.json", Bytes(t.begin(), t.end()));
    }
    Json info() const {
        return Obj()
            .add("work", ustr(dir))
            .add("change", double(change()))
            .add("modified", modified())
            .add("undo_steps", int(step))
            .add("redo_steps", int(steps.size() - 1 - step));
    }
};

// What a command works on: a map (and its working folder when it is open) or a working folder.
struct Target {
    fs::path map, work;
    bool open = false;
};
Target resolve(const std::string& arg) {
    Target t;
    fs::path p = fs::absolute(upath(arg));
    std::error_code ec;
    if (fs::is_directory(p, ec) && fs::exists(p / "work.json", ec)) {
        Work w;
        w.dir = p;
        w.load();
        t.map = w.source, t.work = p, t.open = true;
        return t;
    }
    t.map = p;
    t.work = fs::path(p.native() + fs::path(".work").native());
    t.open = fs::exists(t.work / "work.json", ec);
    return t;
}
Work loadWork(const Target& t) {
    if (!t.open) fail(ustr(t.map) + " is not open: run `stardraft-cli open` first");
    Work w;
    w.dir = t.work;
    w.load();
    return w;
}

// A file's size and time, to tell whether another program changed it.
std::string fileStamp(const fs::path& p) {
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec) return "missing";
    const auto time = fs::last_write_time(p, ec).time_since_epoch().count();
    // (the clock's count is a 128-bit integer on macOS: no to_string takes it)
    return std::to_string(static_cast<unsigned long long>(size)) + ":" + std::to_string(static_cast<long long>(time));
}

bool samePath(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::exists(a, ec) && fs::exists(b, ec)) return fs::equivalent(a, b, ec);
    return a.lexically_normal() == b.lexically_normal();
}

bool isChk(const fs::path& p) { return lower(ustr(p.extension())) == ".chk"; }

// The scenario of a map file (.scm, .scx or .chk).
Bytes readScenario(const fs::path& map) {
    if (isChk(map)) return readBytes(map);
    std::string err;
    Bytes raw;
    if (!readMapChk(map, raw, err)) fail(err);
    return raw;
}

// --- Names ---------------------------------------------------------------------------------------------------------

const IsomTerrainTable* terrainTable(const Editor& ed) { return IsomTerrainTable::forEra(ed.era()); }

uint16_t terrainId(const Editor& ed, const Json& v, const char* what) {
    const IsomTerrainTable* t = terrainTable(ed);
    if (!t) fail("this tileset has no terrain table");
    if (v.type == Json::Type::Number) {
        if (!t->isTerrain(uint16_t(v.n))) fail(std::string(what) + ": " + std::to_string(int(v.n)) + " is not a terrain of this tileset");
        return uint16_t(v.n);
    }
    for (uint16_t i = 1; i <= t->terrainCount(); ++i)
        if (t->isTerrain(i) && lower(t->terrainName(i)) == lower(v.s)) return i;
    fail(std::string(what) + ": no terrain \"" + v.s + "\" in this tileset (see `get <map> terrains`)");
}

uint16_t unitTypeId(const Editor& ed, const Json& v, const char* what) {
    if (v.type == Json::Type::Number) {
        if (v.n < 0 || v.n >= double(ed.unitTypes().size()) || (v.n >= UnitTypes::kCount && ed.unitTypes()[uint16_t(v.n)].name.empty()))  // (a mod's new units)
            fail(std::string(what) + ": no unit type " + std::to_string(int(v.n)));
        return uint16_t(v.n);
    }
    if (auto id = ed.unitTypes().findByName(v.s)) return *id;
    fail(std::string(what) + ": no unit type \"" + v.s + "\" (see `get <map> unit-types`)");
}

std::string doodadName(const Editor& ed, const DoodadType& t) {
    return t.groupString ? ed.unitTypes().statText(t.groupString - 1) : std::string();
}

const char* controllerName(Editor::Controller c) {
    switch (c) {
    case Editor::Controller::Inactive: return "inactive";
    case Editor::Controller::GameComputer: return "game_computer";
    case Editor::Controller::Occupied: return "occupied";
    case Editor::Controller::Unused: return "unused";
    case Editor::Controller::Rescue: return "rescue";
    case Editor::Controller::Computer: return "computer";
    case Editor::Controller::Human: return "human";
    case Editor::Controller::Neutral: return "neutral";
    case Editor::Controller::Closed: return "closed";
    }
    return "unknown";
}
const char* raceName(Editor::Race r) {
    switch (r) {
    case Editor::Race::Zerg: return "zerg";
    case Editor::Race::Terran: return "terran";
    case Editor::Race::Protoss: return "protoss";
    case Editor::Race::Independent: return "independent";
    case Editor::Race::Neutral: return "neutral";
    case Editor::Race::UserSelect: return "user_select";
    case Editor::Race::Random: return "random";
    case Editor::Race::Inactive: return "inactive";
    }
    return "unknown";
}

// --- Reading the map (get) ---------------------------------------------------------------------------------------

// The players a listing shows: 1 to 8 (players 9 to 12 have no force and no color).
std::vector<int> listedPlayers(const Editor&) {
    std::vector<int> out;
    for (int p = 0; p < 8; ++p) out.push_back(p);
    return out;
}

Json playerJson(const Editor& ed, int p) {
    const Editor::Player pl = ed.player(p);
    Obj o;
    // (a byte with no name: its number)
    const std::string ctrl = controllerName(pl.controller), race = raceName(pl.race);
    o.add("player", p + 1);
    if (ctrl == "unknown") o.add("controller", int(pl.controller));
    else o.add("controller", ctrl);
    if (race == "unknown") o.add("race", int(pl.race));
    else o.add("race", race);
    if (p >= 8) return o;  // (players 9-12: no force, no color)
    o.add("force", pl.force + 1);
    switch (pl.color.kind) {
    case Editor::PlayerColor::Random: o.add("color", "random"); break;
    case Editor::PlayerColor::Choice: o.add("color", "choice"); break;
    case Editor::PlayerColor::Custom: {
        char b[16];
        std::snprintf(b, sizeof b, "#%06X", unsigned(pl.color.rgb));
        o.add("color", b);
        break;
    }
    case Editor::PlayerColor::Id:
        if (pl.color.id < Editor::kColorIds) o.add("color", Editor::colorIdName(pl.color.id));
        else o.add("color", int(pl.color.id));
        break;
    }
    return o;
}
Json forceJson(const Editor& ed, int f) {
    const Editor::Force fo = ed.force(f);
    return Obj()
        .add("force", f + 1)
        .add("name", fo.name)
        .add("random_start", (fo.flags & Editor::RandomStart) != 0)
        .add("allies", (fo.flags & Editor::Allies) != 0)
        .add("allied_victory", (fo.flags & Editor::AlliedVictory) != 0)
        .add("shared_vision", (fo.flags & Editor::SharedVision) != 0);
}

Json summary(const Editor& ed) {
    int used = 0;
    for (int i = 0; i < ed.locationCount(); ++i) used += ed.locationUsed(i) ? 1 : 0;
    Json players = jarr(), forces = jarr(), problems = jarr();
    for (int p : listedPlayers(ed)) players.items.push_back(playerJson(ed, p));
    for (int f = 0; f < 4; ++f) forces.items.push_back(forceJson(ed, f));
    for (const std::string& s : ed.playabilityProblems()) problems.items.push_back(jstr(s));
    return Obj()
        .add("name", ed.scenarioName())
        .add("description", ed.scenarioDescription())
        .add("tileset", tilesetName(ed.era()))
        .add("width", int(ed.width()))
        .add("height", int(ed.height()))
        .add("pixels", jrect(0, 0, ed.width() * 32, ed.height() * 32))
        .add("units", int(ed.units().size()))
        .add("doodads", int(ed.doodads().size()))
        .add("sprites", int(ed.sprites().size()))
        .add("locations", used)
        .add("players", players)
        .add("forces", forces)
        .add("problems", problems);
}

Json unitJson(const Editor& ed, const Unit& u) {
    return Obj()
        .add("serial", double(u.serial))
        .add("type", int(u.type))
        .add("name", u.type < ed.unitTypes().size() ? ed.unitTypes()[u.type].name : std::string())
        .add("player", u.owner + 1)
        .add("x", int(u.x))
        .add("y", int(u.y))
        .add("hp", int(u.hitPoints))
        .add("shields", int(u.shields))
        .add("energy", int(u.energy))
        .add("resources", double(u.resources))
        .add("hangar", int(u.hangar));
}

// (map_parts.inc)
Json triggersJson(const Editor& ed);
Json briefingsJson(const Editor& ed);
Json unitSettingsJson(const Editor& ed, bool all);
Json upgradeSettingsJson(const Editor& ed, bool all);
Json techSettingsJson(const Editor& ed, bool all);
std::string entryLabel(const std::string& dat, int i);
Json moreGet(const Editor& ed, const std::string& what, bool& known);  // (map_more.inc)

Json getWhat(Editor& ed, const std::string& what, int step, bool all) {
    if (what == "summary") return summary(ed);
    bool more = false;
    if (Json j = moreGet(ed, what, more); more) return j;
    Json a = jarr();
    if (what == "units") {
        for (size_t i = 0; i < ed.units().size(); ++i) {
            Json u = unitJson(ed, ed.units()[i]);
            u.fields.insert(u.fields.begin(), {"index", jnum(double(i))});
            a.items.push_back(u);
        }
    } else if (what == "doodads") {
        for (size_t i = 0; i < ed.doodads().size(); ++i) {
            const Doodad& d = ed.doodads()[i];
            const DoodadType* t = ed.doodadTypes().find(d.id);
            Obj o;
            o.add("index", int(i)).add("id", int(d.id)).add("name", t ? doodadName(ed, *t) : std::string()).add("x", int(d.x)).add("y", int(d.y));
            if (t) o.add("width", int(t->width)).add("height", int(t->height));
            a.items.push_back(o);
        }
    } else if (what == "sprites") {
        for (size_t i = 0; i < ed.sprites().size(); ++i) {
            const MapSprite& s = ed.sprites()[i];
            a.items.push_back(Obj()
                                  .add("index", int(i))
                                  .add("id", int(s.id))
                                  .add("name", (s.flags & SpriteFlag::DrawAsSprite) ? entryLabel("sprites", s.id)
                                                                                   : s.id < ed.unitTypes().size() ? ed.unitTypes()[s.id].name : std::string())
                                  .add("x", int(s.x))
                                  .add("y", int(s.y))
                                  .add("player", s.owner + 1)
                                  .add("as_unit", !(s.flags & SpriteFlag::DrawAsSprite))
                                  .add("doodad_overlay", ed.spriteIsDoodadOverlay(int(i))));
        }
    } else if (what == "locations") {
        for (int i = 0; i < ed.locationCount(); ++i) {
            if (!ed.locationUsed(i)) continue;
            const Rect r = ed.locationEdges(i);
            a.items.push_back(Obj()
                                  .add("location", i + 1)
                                  .add("name", ed.locationName(i))
                                  .add("area", jrect(r.left, r.top, r.right, r.bottom))
                                  .add("excluded_elevations", int(ed.locationElevation(i))));
        }
    } else if (what == "triggers") {
        return triggersJson(ed);
    } else if (what == "briefings") {
        return briefingsJson(ed);
    } else if (what == "unit-settings") {
        return unitSettingsJson(ed, all);
    } else if (what == "upgrade-settings") {
        return upgradeSettingsJson(ed, all);
    } else if (what == "tech-settings") {
        return techSettingsJson(ed, all);
    } else if (what == "files") {
        for (const ArchiveFile& f : ed.archiveFiles()) a.items.push_back(Obj().add("name", f.name).add("bytes", double(f.data.size())));
    } else if (what == "players") {
        for (int p : listedPlayers(ed)) a.items.push_back(playerJson(ed, p));
    } else if (what == "forces") {
        for (int f = 0; f < 4; ++f) a.items.push_back(forceJson(ed, f));
    } else if (what == "terrains") {
        if (const IsomTerrainTable* t = terrainTable(ed))
            for (uint16_t i = 1; i <= t->terrainCount(); ++i)
                if (t->isTerrain(i)) a.items.push_back(Obj().add("id", int(i)).add("name", t->terrainName(i)));
    } else if (what == "unit-types") {
        for (size_t i = 0; i < ed.unitTypes().size(); ++i) {
            const UnitType& t = ed.unitTypes()[uint16_t(i)];
            a.items.push_back(Obj().add("id", int(i)).add("name", t.name).add("group", t.editorGroup));
        }
    } else if (what == "doodad-types") {
        for (const DoodadType& t : ed.doodadTypes().all())
            if (t.inPalette)
                a.items.push_back(Obj().add("id", int(t.id)).add("name", doodadName(ed, t)).add("width", int(t.width)).add("height", int(t.height)));
    } else if (what == "terrain") {
        // The terrain (ISOM id) at every `step` px, row by row: a coarse picture of the ground.
        if (!ed.canPaintTerrain()) fail("the terrain of this map cannot be read (it has no valid ISOM)");
        Json rows = jarr();
        for (int y = 0; y < ed.height() * 32; y += step) {
            Json row = jarr();
            for (int x = 0; x < ed.width() * 32; x += step) row.items.push_back(jnum(ed.terrainAt(x, y)));
            rows.items.push_back(row);
        }
        return Obj().add("step", step).add("rows", rows);
    } else {
        fail("get: unknown part \"" + what + "\"");
    }
    return a;
}

// --- Editing (apply) -----------------------------------------------------------------------------------------------

const Json& need(const Json& op, const char* k) {
    const Json* v = op.get(k);
    if (!v || v->type == Json::Type::Null) fail(std::string("missing \"") + k + "\"");
    return *v;
}
double num(const Json& op, const char* k) {
    const Json& v = need(op, k);
    if (v.type != Json::Type::Number) fail(std::string("\"") + k + "\" must be a number");
    return v.n;
}
double num(const Json& op, const char* k, double def) { return op.get(k) ? num(op, k) : def; }
std::vector<double> nums(const Json& v, const char* k) {
    if (v.type != Json::Type::Array) fail(std::string("\"") + k + "\" must be a list of numbers");
    std::vector<double> out;
    for (const Json& e : v.items) {
        if (e.type != Json::Type::Number) fail(std::string("\"") + k + "\" must be a list of numbers");
        out.push_back(e.n);
    }
    return out;
}
Rect area(const Json& op, const char* k) {
    const std::vector<double> v = nums(need(op, k), k);
    if (v.size() != 4) fail(std::string("\"") + k + "\" must be [left, top, right, bottom]");
    return Rect{int(v[0]), int(v[1]), int(v[2]), int(v[3])};
}
int player(const Json& op, const char* k, int maxPlayer) {
    const int p = int(num(op, k));
    if (p < 1 || p > maxPlayer) fail(std::string("\"") + k + "\" must be 1-" + std::to_string(maxPlayer));
    return p - 1;
}

std::vector<int> indices(const Json& op, const char* k, size_t count) {
    std::vector<int> out;
    for (double v : nums(need(op, k), k)) {
        if (v < 0 || v >= double(count)) fail(std::string("\"") + k + "\": no index " + std::to_string(int(v)));
        out.push_back(int(v));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());  // (the editor's deletes take each index once)
    return out;
}
int location(const Editor& ed, const Json& op) {
    const int i = int(num(op, "location")) - 1;
    if (i < 0 || i >= ed.locationCount() || !ed.locationUsed(i)) fail("no location " + std::to_string(i + 1));
    return i;
}
// Units by serial ("units", as `get units` gives them) or by index ("unit_indices": for maps whose units share a
// serial): their indices now.
std::vector<int> unitIndices(const Editor& ed, const Json& op) {
    if (op.get("unit_indices")) return indices(op, "unit_indices", ed.units().size());
    std::vector<int> out;
    for (double s : nums(need(op, "units"), "units")) {
        int found = -1, count = 0;
        for (size_t i = 0; i < ed.units().size(); ++i)
            if (ed.units()[i].serial == uint32_t(s)) found = int(i), ++count;
        if (found < 0) fail("no unit with serial " + std::to_string(uint64_t(s)));
        if (count > 1) fail(std::to_string(count) + " units have serial " + std::to_string(uint64_t(s)) + ": name them by \"unit_indices\"");
        out.push_back(found);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}
void selectUnits(Editor& ed, const std::vector<int>& units) {
    ed.clearSelection();
    for (int i : units) ed.select(i, true);
}

Brush brush(const Json& op) {
    Brush b;
    if (const Json* j = op.get("brush")) {
        const std::string shape = lower(j->str("shape", "diamond"));
        if (shape == "square") b.shape = Brush::Square;
        else if (shape == "circle") b.shape = Brush::Circle;
        else if (shape != "diamond") fail("brush shape must be diamond, square or circle");
        b.size = float(num(*j, "size", 1));
    }
    return b;
}

Editor::SelectShape selectShape(const Json& op) {
    const std::string s = lower(op.str("shape", "rect"));
    if (s == "diamond") return Editor::SelectShape::Diamond;
    if (s == "ellipse") return Editor::SelectShape::Ellipse;
    if (s != "rect") fail("shape must be rect, diamond or ellipse");
    return Editor::SelectShape::Rect;
}

#include "map_parts.inc"
#include "map_more.inc"
#include "tools.inc"

// One operation; returns what it did (an object) or fails.
#include "terrain.inc"

Json applyOp(Editor& ed, const Json& op, const std::vector<ClassicAiScript>& ai) {
    const std::string name = op.str("op");
    if (std::optional<Json> done = applyMapPartOp(ed, name, op, ai)) return *done;
    if (std::optional<Json> done = applyMoreOp(ed, name, op)) return *done;
    Obj r;
    if (name == "place_unit") {
        const uint16_t type = unitTypeId(ed, need(op, "type"), "type");
        const PlaceResult p = ed.placeUnit(type, uint8_t(player(op, "player", 12)), int(num(op, "x")), int(num(op, "y")), op.boolean("correct", true));
        if (!p.placed) {
            std::string why;
            for (PlacementIssue i : p.issues) why += (why.empty() ? "" : ", ") + std::string(placementIssueName(i));
            fail("the unit does not fit there" + (why.empty() ? std::string() : " (" + why + ")"));
        }
        const Unit& u = ed.units()[size_t(p.index)];
        return r.add("serial", double(u.serial)).add("x", int(u.x)).add("y", int(u.y));
    }
    if (name == "move_units") {
        const std::vector<int> units = unitIndices(ed, op);
        int dx = int(num(op, "dx", 0)), dy = int(num(op, "dy", 0));
        if (op.get("x") || op.get("y")) {  // to a place: the first unit goes there, the others keep their offsets
            if (units.empty()) fail("no units");
        const Unit& u = ed.units()[size_t(units[0])];
            dx = int(num(op, "x", u.x)) - u.x, dy = int(num(op, "y", u.y)) - u.y;
        }
        selectUnits(ed, units);
        const int moved = ed.moveSelection(dx, dy, op.boolean("correct", true));
        if (!moved && (dx || dy)) fail("the units do not fit there");
        return r.add("moved", moved);
    }
    if (name == "delete_units") {
        selectUnits(ed, unitIndices(ed, op));
        const int n = int(ed.selection().size());
        ed.deleteSelection();
        return r.add("deleted", n);
    }
    if (name == "set_units") {
        const std::vector<int> units = unitIndices(ed, op);
        int changed = 0;
        if (op.get("player")) {
            selectUnits(ed, units);
            changed += ed.setSelectionOwner(uint8_t(player(op, "player", 12)));
        }
        auto percent = [&](const char* k) { return std::optional<int>(op.get(k) ? std::clamp(int(num(op, k)), 0, 100) : -1); };
        const int hp = *percent("hp"), shields = *percent("shields"), energy = *percent("energy");
        const double resources = num(op, "resources", -1), hangar = num(op, "hangar", -1);
        changed += ed.updateUnits(units, [&](Unit& u) {
            if (hp >= 0) u.hitPoints = uint8_t(hp), u.validProps |= UnitProp::HitPoints;
            if (shields >= 0) u.shields = uint8_t(shields), u.validProps |= UnitProp::Shields;
            if (energy >= 0) u.energy = uint8_t(energy), u.validProps |= UnitProp::Energy;
            if (resources >= 0) u.resources = uint32_t(resources), u.validProps |= UnitProp::Resources;
            if (hangar >= 0) u.hangar = uint16_t(hangar), u.validProps |= UnitProp::Hangar;
        });
        return r.add("changed", changed);
    }
    if (name == "replace_units") {
        const uint16_t from = unitTypeId(ed, need(op, "from"), "from"), to = unitTypeId(ed, need(op, "to"), "to");
        return r.add("replaced", ed.replaceUnits(from, to, false));
    }
    if (name == "place_doodad") {
        std::string why;
        if (!ed.placeDoodad(uint16_t(num(op, "doodad")), int(num(op, "x")), int(num(op, "y")), op.boolean("check_terrain", true), &why))
            fail("the doodad does not fit there" + (why.empty() ? std::string() : ": " + why));
        return r.add("index", int(ed.doodads().size()) - 1);
    }
    if (name == "move_doodad") {
        const int index = int(num(op, "doodad"));
        if (index < 0 || index >= int(ed.doodads().size())) fail("no doodad " + std::to_string(index));
        std::string why;
        if (!ed.moveDoodad(index, int(num(op, "x")), int(num(op, "y")), op.boolean("check_terrain", true), &why))
            fail("the doodad does not fit there" + (why.empty() ? std::string() : ": " + why));
        return r.add("index", int(ed.doodads().size()) - 1);
    }
    if (name == "delete_doodads") {
        const std::vector<int> d = indices(op, "doodads", ed.doodads().size());
        ed.deleteDoodads(d);
        return r.add("deleted", int(d.size()));
    }
    if (name == "place_sprite") {
        if (!ed.placeSprite(spriteId(num(op, "sprite"), "sprite"),int(num(op, "x")), int(num(op, "y")), uint8_t(player(op, "player", 12))))
            fail("the sprite cannot go there");
        return r.add("index", int(ed.sprites().size()) - 1);
    }
    if (name == "move_sprite") {
        const int index = int(num(op, "sprite"));
        if (index < 0 || index >= int(ed.sprites().size())) fail("no sprite " + std::to_string(index));
        if (!ed.moveSprite(index, int(num(op, "x")), int(num(op, "y")))) fail("the sprite cannot go there");
        return r;
    }
    if (name == "delete_sprites") {
        const std::vector<int> s = indices(op, "sprites", ed.sprites().size());
        ed.deleteSprites(s);
        return r.add("deleted", int(s.size()));
    }
    if (name == "paint_terrain") {
        if (!ed.canPaintTerrain()) fail("the terrain of this map cannot be painted (it has no valid ISOM)");
        const uint16_t t = terrainId(ed, need(op, "terrain"), "terrain");
        const Brush b = brush(op);
        const Json& points = need(op, "points");
        if (points.type != Json::Type::Array) fail("\"points\" must be a list of [x, y]");
        // The way between the points is painted too, at most half a brush apart (as a drag in the editor:
        // core/map_input.inc), so a stroke is one line, not a dab at each point.
        const float step = std::max(32.0f, std::min(b.size, b.height()) * 32);
        ed.beginTerrainStroke();
        bool first = true;
        double lx = 0, ly = 0;
        for (const Json& p : points.items) {
            const std::vector<double> xy = nums(p, "points");
            if (xy.size() != 2) fail("each point must be [x, y]");
            if (!first) {
                const double dx = xy[0] - lx, dy = xy[1] - ly;
                const int n = int(std::hypot(dx, dy) / step);
                for (int k = 1; k <= n; ++k) ed.paintBrush(int(lx + dx * k / (n + 1)), int(ly + dy * k / (n + 1)), t, b);
            }
            ed.paintBrush(int(xy[0]), int(xy[1]), t, b);
            lx = xy[0], ly = xy[1], first = false;
        }
        ed.endTerrainStroke();
        return r.add("units_removed", ed.takeUnitsRemovedByTerrain()).add("doodads_removed", ed.takeDoodadsRemovedByTerrain());
    }
    if (name == "paint_area") {
        // The area painted over with the smallest square brush, as one stroke (each corner in it gets the terrain; the
        // terrain correction makes the edges). Replacing each other terrain in the area leaves holes where a terrain
        // cannot border the new one.
        if (!ed.canPaintTerrain()) fail("the terrain of this map cannot be painted (it has no valid ISOM)");
        const uint16_t t = terrainId(ed, need(op, "terrain"), "terrain");
        const Rect a = area(op, "area").normalized();
        const Editor::SelectShape shape = selectShape(op);
        Brush b;
        b.shape = Brush::Square, b.size = 1;
        ed.beginTerrainStroke();
        for (int y = a.top; y <= a.bottom; y += 32)
            for (int x = a.left; x <= a.right; x += 64)
                if (Editor::inSelectShape(a, shape, x, y)) ed.paintBrush(x, y, t, b);
        ed.endTerrainStroke();
        return r.add("units_removed", ed.takeUnitsRemovedByTerrain()).add("doodads_removed", ed.takeDoodadsRemovedByTerrain());
    }
    if (name == "remix_terrain") return remixSelection(ed, op);
    if (name == "protect_terrain") {
        return r.add("changed_tiles", ed.protectTiles(selectionTiles(ed, op), op.boolean("protected", true)));
    }
    if (name == "set_fog") {
        const auto players = nums(need(op, "players"), "players");
        uint8_t bits = 0;
        for (double p : players) {
            if (p < 1 || p > 8 || std::floor(p) != p) fail("fog players must be integers from 1 to 8");
            bits |= uint8_t(1u << (int(p) - 1));
        }
        if (!bits) fail("players must contain at least one player");
        return r.add("changed_tiles", ed.setFog(selectionTiles(ed, op), bits, op.boolean("unexplored", true)));
    }
    if (name == "fill_terrain") {
        if (!ed.canPaintTerrain()) fail("the terrain of this map cannot be painted (it has no valid ISOM)");
        const uint16_t t = terrainId(ed, need(op, "terrain"), "terrain");
        const bool changed = ed.fillTerrain(int(num(op, "x")), int(num(op, "y")), t);
        return r.add("changed", changed).add("units_removed", ed.takeUnitsRemovedByTerrain()).add("doodads_removed", ed.takeDoodadsRemovedByTerrain());
    }
    if (name == "replace_terrain") {
        if (!ed.canPaintTerrain()) fail("the terrain of this map cannot be painted (it has no valid ISOM)");
        const uint16_t from = terrainId(ed, need(op, "from"), "from"), to = terrainId(ed, need(op, "to"), "to");
        std::optional<Rect> a;
        if (op.get("area")) a = area(op, "area").normalized();
        const int n = ed.replaceTerrain(from, to, a ? &*a : nullptr, int(selectShape(op)));
        return r.add("corners", n).add("units_removed", ed.takeUnitsRemovedByTerrain()).add("doodads_removed", ed.takeDoodadsRemovedByTerrain());
    }
    if (name == "create_location") {
        const Rect a = area(op, "area").normalized();
        if (a.right <= a.left || a.bottom <= a.top) fail("the area is empty");
        const int i = ed.createLocation(a, false, 3, op.str("name"));
        if (i < 0) fail("the map has no free location");
        return r.add("location", i + 1);
    }
    if (name == "set_location") {
        const int i = location(ed, op);
        Editor::LocationEdit e;
        e.name = op.str("name");
        e.rect = op.get("area") ? area(op, "area") : ed.locationRect(i);
        e.excluded = uint16_t(num(op, "excluded_elevations", ed.locationElevation(i)));
        std::string why;
        if (!ed.editLocation(i, e, &why) && !why.empty()) fail(why);
        return r;
    }
    if (name == "delete_location") {
        ed.deleteLocation(location(ed, op));
        return r;
    }
    if (name == "set_player") {
        const int p = player(op, "player", 12);
        Editor::Player pl = ed.player(p);
        // (a number 0-255: the byte as it is, as the Players page's typed value)
        auto byteOf = [](const Json& c, const char* what) {
            if (c.n < 0 || c.n > 255 || c.n != double(int(c.n))) fail(std::string(what) + " must be a number from 0 to 255");
            return uint8_t(c.n);
        };
        if (const Json* c = op.get("controller")) {
            const std::string s = lower(c->s);
            bool ok = false;
            if (c->type == Json::Type::Number) pl.controller = Editor::Controller(byteOf(*c, "controller")), ok = true;
            for (int v = 0; v <= 8 && !ok; ++v)
                if (s == controllerName(Editor::Controller(v))) pl.controller = Editor::Controller(v), ok = true;
            if (!ok) fail("controller must be human, computer, rescue, neutral, closed, inactive, game_computer, occupied, unused or 0-255");
        }
        if (const Json* c = op.get("race")) {
            const std::string s = lower(c->s);
            bool ok = false;
            if (c->type == Json::Type::Number) pl.race = Editor::Race(byteOf(*c, "race")), ok = true;
            for (int v = 0; v <= 7 && !ok; ++v)
                if (s == raceName(Editor::Race(v))) pl.race = Editor::Race(v), ok = true;
            if (!ok) fail("race must be zerg, terran, protoss, independent, neutral, user_select, random, inactive or 0-255");
        }
        if (p == 11 && (op.get("force") || op.get("color"))) fail("Player 12 (neutral) has no force and no color");
        if (p >= 8 && (op.get("force") || op.get("color"))) fail("players 9-11 have no force and no color");
        if (op.get("force")) pl.force = player(op, "force", 4);
        if (const Json* c = op.get("color")) {
            const std::string s = lower(c->s);
            if (c->type == Json::Type::Number) pl.color = {Editor::PlayerColor::Id, byteOf(*c, "color"), 0};
            else if (s == "random") pl.color.kind = Editor::PlayerColor::Random;
            else if (s == "choice") pl.color.kind = Editor::PlayerColor::Choice;
            else {
                bool ok = false;
                for (int id = 0; id < Editor::kColorIds; ++id)
                    if (s == lower(Editor::colorIdName(id))) pl.color = {Editor::PlayerColor::Id, uint8_t(id), 0}, ok = true;
                if (!ok) fail("no color \"" + c->s + "\"");
            }
        }
        ed.setPlayer(p, pl);
        return playerJson(ed, p);
    }
    if (name == "set_force") {
        const int f = player(op, "force", 4);
        Editor::Force fo = ed.force(f);
        if (op.get("name")) fo.name = op.str("name");
        auto flag = [&](const char* k, uint8_t bit) {
            if (const Json* v = op.get(k)) fo.flags = v->b ? uint8_t(fo.flags | bit) : uint8_t(fo.flags & ~bit);
        };
        flag("random_start", Editor::RandomStart), flag("allies", Editor::Allies), flag("allied_victory", Editor::AlliedVictory),
            flag("shared_vision", Editor::SharedVision);
        ed.setForce(f, fo);
        return forceJson(ed, f);
    }
    if (name == "set_scenario") {
        ed.setScenarioText(op.get("name") ? op.str("name") : ed.scenarioName(), op.get("description") ? op.str("description") : ed.scenarioDescription());
        return r;
    }
    if (name == "resize_map") {
        uint16_t era = ed.era();
        if (const Json* t = op.get("tileset")) {
            bool ok = false;
            for (uint16_t e = 0; e < 8; ++e)
                if (lower(t->s) == tilesetName(e)) era = e, ok = true;
            if (!ok) fail("tileset must be badlands, platform, install, ashworld, jungle, desert, ice or twilight");
        }
        uint16_t fill = 0;
        if (const IsomTerrainTable* t = IsomTerrainTable::forEra(era)) {
            for (uint16_t i = t->terrainCount(); i >= 1; --i)
                if (t->isTerrain(i)) fill = i;  // the first terrain
            if (const Json* f = op.get("fill")) {
                if (f->type == Json::Type::Number) fill = uint16_t(f->n);
                else
                    for (uint16_t i = 1; i <= t->terrainCount(); ++i)
                        if (t->isTerrain(i) && lower(t->terrainName(i)) == lower(f->s)) fill = i;
            }
        }
        std::string err;
        if (!ed.resizeMap(uint16_t(num(op, "width", ed.width())), uint16_t(num(op, "height", ed.height())), era, int(num(op, "shift_x", 0)),
                          int(num(op, "shift_y", 0)), fill, err))
            fail(err);
        return r.add("width", int(ed.width())).add("height", int(ed.height()));
    }
    if (name == "place_tiles") {
        const Rect a = area(op, "tiles");
        return r.add("changed", ed.placeTiles(a.left, a.top, a.right, a.bottom, uint16_t(num(op, "value"))));
    }
    fail("unknown op \"" + name + "\" (see `stardraft-cli ops`)");
}

// --- Rendering -----------------------------------------------------------------------------------------------------

// A 3x5 font for the labels (digits, '-' and a few letters).
const char* glyph(char c) {
    switch (c) {
    case '0': return "111101101101111";
    case '1': return "010110010010111";
    case '2': return "111001111100111";
    case '3': return "111001111001111";
    case '4': return "101101111001001";
    case '5': return "111100111001111";
    case '6': return "111100111101111";
    case '7': return "111001010010010";
    case '8': return "111101111101111";
    case '9': return "111101111001111";
    case '-': return "000000111000000";
    case 'L': return "100100100100111";
    case 'A': return "010101111101101";
    case 'B': return "110101110101110";
    case 'C': return "011100100100011";
    case 'D': return "110101101101110";
    case 'E': return "111100110100111";
    case 'F': return "111100110100100";
    case 'G': return "011100101101011";
    case 'H': return "101101111101101";
    case 'I': return "111010010010111";
    case 'J': return "001001001101010";
    case 'K': return "101101110101101";
    case 'M': return "101111111101101";
    case 'N': return "110101101101101";
    case 'O': return "010101101101010";
    case 'P': return "110101110100100";
    case 'Q': return "010101101110011";
    case 'R': return "110101110101101";
    case 'S': return "011100010001110";
    case 'T': return "111010010010010";
    case 'U': return "101101101101111";
    case 'V': return "101101101101010";
    case 'W': return "101101111111101";
    case 'X': return "101101010101101";
    case 'Y': return "101101010010010";
    case 'Z': return "111001010100111";
    case '/': return "001001010100100";
    case ':': return "000010000010000";
    case ',': return "000000000010100";
    case '.': return "000000000000010";
    }
    return "000000000000000";
}

struct Canvas {
    Image img;
    void blend(int x, int y, uint32_t rgb, int alpha) {
        if (x < 0 || y < 0 || x >= img.width || y >= img.height) return;
        uint8_t* d = &img.rgba[(size_t(y) * img.width + x) * 4];
        const uint8_t c[3] = {uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb)};
        for (int k = 0; k < 3; ++k) d[k] = uint8_t((c[k] * alpha + d[k] * (255 - alpha)) / 255);
    }
    void rect(int l, int t, int r, int b, uint32_t rgb, int alpha, int width) {
        for (int w = 0; w < width; ++w) {
            for (int x = l; x <= r; ++x) blend(x, t + w, rgb, alpha), blend(x, b - w, rgb, alpha);
            for (int y = t + width; y <= b - width; ++y) blend(l + w, y, rgb, alpha), blend(r - w, y, rgb, alpha);
        }
    }
    void text(int x, int y, const std::string& s, uint32_t rgb, int scale = 2) {
        // A dark box behind it, so it reads on any ground.
        const int w = int(s.size()) * 4 * scale + scale, h = 7 * scale;
        for (int yy = y - scale; yy < y - scale + h; ++yy)
            for (int xx = x - scale; xx < x - scale + w; ++xx) blend(xx, yy, 0x000000, 160);
        for (size_t i = 0; i < s.size(); ++i) {
            const char* g = glyph(s[i]);
            for (int gy = 0; gy < 5; ++gy)
                for (int gx = 0; gx < 3; ++gx)
                    if (g[gy * 3 + gx] == '1')
                        for (int sy = 0; sy < scale; ++sy)
                            for (int sx = 0; sx < scale; ++sx) blend(x + int(i) * 4 * scale + gx * scale + sx, y + gy * scale + sy, rgb, 255);
        }
    }
};

struct RenderOptions {
    double left = 0, top = 0, right = 0, bottom = 0;  // map pixels
    double zoom = 1;
    bool units = true, sprites = true, locations = false;
    int grid = 0;  // map pixels between grid lines (0: none)
    bool hd = false;  // StarCraft: Remastered's HD art (render_hd.inc), else the SD graphics
};

// The sprites and units of the area in the order they are drawn: by their y.
struct RenderItem {
    int y;
    bool unit;
    size_t index;
};
std::vector<RenderItem> renderItems(Editor& ed, const RenderOptions& o) {
    std::vector<RenderItem> items;
    const int margin = 256;  // pictures are at most this far from their origin
    auto inView = [&](int x, int y) { return x >= o.left - margin && x <= o.right + margin && y >= o.top - margin && y <= o.bottom + margin; };
    if (o.sprites)
        for (size_t i = 0; i < ed.sprites().size(); ++i)
            if (inView(ed.sprites()[i].x, ed.sprites()[i].y)) items.push_back({ed.sprites()[i].y, false, i});
    if (o.units)
        for (size_t i = 0; i < ed.units().size(); ++i)
            if (inView(ed.units()[i].x, ed.units()[i].y)) items.push_back({ed.units()[i].y, true, i});
    std::stable_sort(items.begin(), items.end(), [](const RenderItem& a, const RenderItem& b) { return a.y < b.y; });
    return items;
}

// The area at 1/`scale` (a power of 2): the terrain box-filtered, then the sprites and units drawn on it.
Image renderBase(Editor& ed, const RenderOptions& o, int scale) {
    const int left = int(std::floor(o.left)), top = int(std::floor(o.top));
    Image base;
    base.width = std::max(1, int(std::ceil((o.right - left) / scale)));
    base.height = std::max(1, int(std::ceil((o.bottom - top) / scale)));
    std::vector<uint32_t> sum(size_t(base.width) * base.height * 3, 0);
    const Tileset& ts = ed.tileset();
    const TerrainLayer& terrain = ed.terrain();
    std::map<int, std::vector<uint8_t>> tiles;  // megatile -> 32x32 RGB
    auto tilePixels = [&](int mega) -> const std::vector<uint8_t>& {
        auto it = tiles.find(mega);
        if (it != tiles.end()) return it->second;
        std::vector<uint8_t> px(32 * 32 * 3, 0);
        if (mega < 0 || size_t(mega) >= ts.megatiles.size()) {
            for (size_t p = 0; p < px.size(); p += 3) px[p] = 255, px[p + 2] = 255;
        } else {
            const auto& refs = ts.megatiles[size_t(mega)];
            for (int m = 0; m < 16; ++m) {
                const bool flip = refs[m] & 1;
                const size_t mini = refs[m] >> 1;
                for (int py = 0; py < 8; ++py)
                    for (int pxl = 0; pxl < 8; ++pxl) {
                        const uint8_t idx = mini < ts.minitiles.size() ? ts.minitiles[mini][py * 8 + (flip ? 7 - pxl : pxl)] : 0;
                        uint8_t* d = &px[(size_t((m / 4) * 8 + py) * 32 + (m % 4) * 8 + pxl) * 3];
                        d[0] = ts.palette[idx].r, d[1] = ts.palette[idx].g, d[2] = ts.palette[idx].b;
                    }
            }
        }
        return tiles.emplace(mega, std::move(px)).first->second;
    };
    const int tx0 = std::max(0, left / 32), ty0 = std::max(0, top / 32);
    const int tx1 = std::min(int(terrain.width), int(std::ceil(o.right / 32))), ty1 = std::min(int(terrain.height), int(std::ceil(o.bottom / 32)));
    for (int ty = ty0; ty < ty1; ++ty)
        for (int tx = tx0; tx < tx1; ++tx) {
            const std::vector<uint8_t>& px = tilePixels(ts.megatileFor(terrain.tiles[size_t(ty) * terrain.width + tx]));
            for (int y = 0; y < 32; ++y) {
                const int my = ty * 32 + y - top;
                if (my < 0 || my / scale >= base.height) continue;
                for (int x = 0; x < 32; ++x) {
                    const int mx = tx * 32 + x - left;
                    if (mx < 0 || mx / scale >= base.width) continue;
                    uint32_t* s = &sum[(size_t(my / scale) * base.width + mx / scale) * 3];
                    const uint8_t* p = &px[(size_t(y) * 32 + x) * 3];
                    s[0] += p[0], s[1] += p[1], s[2] += p[2];
                }
            }
        }
    base.rgba.assign(size_t(base.width) * base.height * 4, 255);
    const uint32_t area = uint32_t(scale * scale);
    for (size_t i = 0; i < size_t(base.width) * base.height; ++i)
        for (int k = 0; k < 3; ++k) base.rgba[i * 4 + k] = uint8_t(sum[i * 3 + k] / area);  // (outside the map: black)

    // A picture with its origin at map pixel (x, y), alpha-blended and point-sampled at the base's scale.
    auto blit = [&](const Sprite& s, int x, int y) {
        const int l = x - s.originX - left, t = y - s.originY - top;
        for (int sy = 0; sy < s.height; sy += 1) {
            const int by = t + sy;
            if (by < 0 || by % scale || by / scale >= base.height) continue;
            for (int sx = 0; sx < s.width; ++sx) {
                const int bx = l + sx;
                if (bx < 0 || bx % scale || bx / scale >= base.width) continue;
                const uint8_t* src = &s.rgba[(size_t(sy) * s.width + sx) * 4];
                if (!src[3]) continue;
                uint8_t* d = &base.rgba[(size_t(by / scale) * base.width + bx / scale) * 4];
                for (int k = 0; k < 3; ++k) d[k] = uint8_t((src[k] * src[3] + d[k] * (255 - src[3])) / 255);
            }
        }
    };
    UnitSprites& sp = ed.unitSprites();
    for (const RenderItem& it : renderItems(ed, o)) {
        if (it.unit) {
            const Unit& u = ed.units()[it.index];
            if (const Sprite* s = sp.unitSprite(u.type, u.owner, ts)) blit(*s, u.x, u.y);
            continue;
        }
        const MapSprite& m = ed.sprites()[it.index];
        if (!(m.flags & SpriteFlag::DrawAsSprite)) {  // a unit drawn as a sprite
            if (const Sprite* s = sp.unitSprite(m.id, uint8_t(std::min<int>(m.owner, 11)), ts)) blit(*s, m.x, m.y);
            continue;
        }
        const int image = sp.imageForSprite(m.id);
        const Grp* g = sp.grp(image);
        if (!g) continue;
        // Its image with the overlays that its script makes: the ones on top, then the shadows (they only fill empty
        // pixels), as makeUnitSprite does.
        const ImageScript& script = sp.script(image);
        const int frame = script.startFrameOn(ed.era());
        const bool flip = script.startFlipped;
        const uint8_t owner = uint8_t(std::min<int>(m.owner, 11));
        Sprite s;
        s.width = g->width, s.height = g->height;
        for (const auto* list : {&script.under, &script.over})
            for (const ImageScript::Overlay& ov : *list)
                if (const Grp* og = sp.grp(ov.image))
                    s.width = std::max(s.width, og->width + 2 * std::abs(ov.x)), s.height = std::max(s.height, og->height + 2 * std::abs(ov.y));
        s.originX = s.width / 2, s.originY = s.height / 2;
        s.rgba.assign(size_t(s.width) * s.height * 4, 0);
        const auto blendOf = [&](int img) {
            const int fn = sp.drawFunction(img);
            return fn == 10 ? UnitSprites::Blend::Shadow : fn == 9 ? UnitSprites::Blend::Glow : UnitSprites::Blend::Normal;
        };
        sp.drawImage(s, image, frame, flip, owner, ts, 0, 0, blendOf(image));
        for (const ImageScript::Overlay& ov : script.over)
            sp.drawImage(s, ov.image, sp.script(ov.image).initFrame, sp.script(ov.image).startFlipped, owner, ts, flip ? -ov.x : ov.x, ov.y, blendOf(ov.image));
        for (const ImageScript::Overlay& ov : script.under)
            if (sp.isShadow(ov.image)) sp.drawImage(s, ov.image, frame, flip, owner, ts, flip ? -ov.x : ov.x, ov.y, UnitSprites::Blend::Shadow);
        blit(s, m.x, m.y);
    }
    return base;
}

#include "render_hd.inc"  // renderBaseHd: --graphics hd

Image render(Editor& ed, const RenderOptions& o) {
    const int outW = std::max(1, int(std::lround((o.right - o.left) * o.zoom))), outH = std::max(1, int(std::lround((o.bottom - o.top) * o.zoom)));
    if (double(outW) * outH > 64.0 * 1024 * 1024) fail("the picture would be too large (" + std::to_string(outW) + "x" + std::to_string(outH) + "): use a smaller --zoom or --size");
    double perMap = 1;  // the base's pixels in a map pixel
    int left = int(std::floor(o.left)), top = int(std::floor(o.top));  // the base's origin, map pixels
    Image base;
    if (o.hd) {
        base = renderBaseHd(ed, o, perMap, left, top);
    } else {
        int scale = 1;
        while (scale < 32 && o.zoom * scale * 2 <= 1.0) scale *= 2;
        base = renderBase(ed, o, scale), perMap = 1.0 / scale;
    }
    // The base to the output size: an average of the base pixels under each output pixel (nearest when enlarging).
    const double ratio = perMap / o.zoom;
    const double offX = (o.left - left) * perMap, offY = (o.top - top) * perMap;
    Canvas c;
    c.img.width = outW, c.img.height = outH;
    c.img.rgba.assign(size_t(outW) * outH * 4, 255);
    for (int oy = 0; oy < outH; ++oy) {
        const int y0 = std::clamp(int(offY + oy * ratio), 0, base.height - 1), y1 = std::clamp(std::max(y0 + 1, int(offY + (oy + 1) * ratio)), y0 + 1, base.height);
        for (int ox = 0; ox < outW; ++ox) {
            const int x0 = std::clamp(int(offX + ox * ratio), 0, base.width - 1), x1 = std::clamp(std::max(x0 + 1, int(offX + (ox + 1) * ratio)), x0 + 1, base.width);
            uint32_t s[3] = {0, 0, 0};
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                    for (int k = 0; k < 3; ++k) s[k] += base.rgba[(size_t(y) * base.width + x) * 4 + k];
            const uint32_t n = uint32_t((y1 - y0) * (x1 - x0));
            uint8_t* d = &c.img.rgba[(size_t(oy) * outW + ox) * 4];
            for (int k = 0; k < 3; ++k) d[k] = uint8_t(s[k] / n);
        }
    }
    auto toX = [&](double mx) { return int(std::lround((mx - o.left) * o.zoom)); };
    auto toY = [&](double my) { return int(std::lround((my - o.top) * o.zoom)); };
    if (o.grid > 0) {
        for (int mx = int(std::ceil(o.left / o.grid)) * o.grid; mx <= o.right; mx += o.grid) {
            for (int y = 0; y < outH; ++y) c.blend(toX(mx), y, 0xFFFFFF, 70);
            c.text(toX(mx) + 3, 3, std::to_string(mx), 0xFFFFFF);
        }
        for (int my = int(std::ceil(o.top / o.grid)) * o.grid; my <= o.bottom; my += o.grid) {
            for (int x = 0; x < outW; ++x) c.blend(x, toY(my), 0xFFFFFF, 70);
            if (my > o.top) c.text(3, toY(my) + 3, std::to_string(my), 0xFFFFFF);
        }
    }
    if (o.locations)
        for (int i = 0; i < ed.locationCount(); ++i) {
            if (!ed.locationUsed(i) || i == kAnywhereLocation) continue;
            const Rect r = ed.locationRect(i);
            if (r.right < o.left || r.left > o.right || r.bottom < o.top || r.top > o.bottom) continue;
            c.rect(toX(r.left), toY(r.top), toX(r.right) - 1, toY(r.bottom) - 1, 0x40A0FF, 230, 2);
            c.text(toX(r.left) + 4, toY(r.top) + 4, "L" + std::to_string(i + 1), 0x80C8FF);
        }
    return c.img;
}

// --- Commands ------------------------------------------------------------------------------------------------------

struct Timer {
    bool on = false;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    void step(const char* what) {
        if (!on) return;
        const auto now = std::chrono::steady_clock::now();
        std::fprintf(stderr, "%-24s %8.1f ms\n", what, std::chrono::duration<double, std::milli>(now - t0).count());
        t0 = now;
    }
};

struct Session {
    Args args;
    Timer timer;
    GameData data;
    bool dataOpen = false;
    bool serving = false;        // serve: a request cannot read the ops from stdin (the next requests are on it)
    std::string installWord;     // serve: the --install the game data was opened with (later requests must agree)
    bool installKnown = false;
    std::unique_ptr<GameData> modData;  // (the editor below reads it)
    std::unique_ptr<Editor> ed;

    // The game data of a map: with the files of the mod in --mod <folder> on top (stardraft/mod_data.h).
    // `map`: it can have .dat files and a light of its own.
    const GameData& mapData(const fs::path& map = {}) {
        if (!dataOpen) {
            openGameData(data, args.get("install"));
            dataOpen = true;
            timer.step("open the game data");
        }
        if (args.get("mod").empty()) return data;
        ed.reset(), modData = std::make_unique<GameData>();  // (each time: its files can have changed since the last request)
        std::string err;
        if (!kDevFeatures) fail("--mod: this build has no maps with a mod");  // (not public yet: docs/spec/shell.md SHL-150)
        if (!mod_data::open(*modData, data, upath(args.get("mod")), err, map)) fail(err);
        if (const auto notes = mod_data::notes(*modData); !notes.empty()) std::fprintf(stderr, "%s\n", notes.front().c_str());
        return *modData;
    }

    // The map of a target as it is now: the working folder's current step when it is open, else the map file.
    Editor& load(const Target& t) {
        const GameData& from = mapData(t.map);
        ed = std::make_unique<Editor>(from);
        const std::optional<Work> work = t.open ? std::optional<Work>(loadWork(t)) : std::nullopt;
        const fs::path file = work ? work->current() : t.map;
        std::string err;
        if (!ed->open(file, err)) fail(err);
        classicSetUnitTypeCount(args.get("mod").empty() ? 233 : uint32_t(ed->unitTypes().size()), 261);  // (a mod's units in the triggers)
        if (work) {
            std::optional<std::string> protection = work->steps[work->step].protection;
            if (!protection && !isChk(work->source)) {
                Bytes bytes;
                if (readMapFile(work->sourceCopy(), bytes, err, kMapSettingsFile)) {
                    std::map<std::string, Settings::Value> settings;
                    if (Settings::fromText(std::string(bytes.begin(), bytes.end()), settings))
                        if (const auto it = settings.find("ProtectedTerrain"); it != settings.end())
                            if (const auto* value = std::get_if<std::string>(&it->second)) protection = *value;
                }
            }
            std::vector<uint8_t> mask;
            if (protection && Editor::protectedTilesFromText(*protection, ed->width(), ed->height(), mask))
                ed->setProtectedTiles(std::move(mask));
        }
        // A protected map (map_protection.h): the program opens it as view only; the CLI's commands read it out or save
        // it, so none of them takes it.
        if (ed->isProtectedMap()) fail("The map is protected: stardraft-cli does not read or change it (" + ed->mapProtection() + ")");
        timer.step("open the map");
        return *ed;
    }
};

Json fileInfo(const Target& t) {
    Obj o;
    o.add("map", ustr(t.map));
    if (t.open) {
        const Json w = loadWork(t).info();
        for (const auto& f : w.fields) o.add(f.first, f.second);
    }
    return o;
}

Json cmdOpen(Session& s) {
    const Target t = resolve(s.args.positional.at(0));
    if (t.open) {
        if (!s.args.has("reopen")) {
            const Work w = loadWork(t);
            fail(ustr(t.map) + " is open already (" + std::string(w.modified() ? "with changes that are not saved" : "no changes") +
                 "): go on with it, or `close` it, or `open --reopen` to start again from the map file");
        }
    }
    std::error_code ec;
    if (!fs::exists(t.map, ec)) fail("no file " + ustr(t.map));
    const Bytes raw = readScenario(t.map);
    // Check that the editor can open it before the folder is made.
    Target probe = t;
    probe.open = false;
    Editor& ed = s.load(probe);
    if (t.open) {
        Work old = loadWork(t);
        for (size_t i = 0; i < old.steps.size(); ++i) fs::remove(old.stepFile(i), ec);
    }
    fs::create_directories(t.work / "steps");
    Work w;
    w.dir = t.work, w.source = t.map;
    w.steps = {{1, "open", std::nullopt}};
    w.nextChange = 2, w.savedChange = 1;
    w.stamp = fileStamp(t.map);
    writeBytes(w.stepFile(0), raw);
    writeBytes(w.sourceCopy(), readBytes(t.map));
    w.save();
    return Obj().add("map", ustr(t.map)).add("work", ustr(w.dir)).add("change", 1).add("summary", summary(ed));
}

// A new map file: the size, the tileset and the terrain it is filled with; or (--generate <seed or seed code>) a Melee
// map from the generator (map_gen.h): --players 2-4, --bases <per player>, --rush, --openness, --height (0-100), --water
// (0-25, percent of the map), --coast (the water along the edge), --doodads (0-100), --land-scale (50-200), --edges,
// --detail, --roughness (0-100), --symmetry (a name of meleeSymmetryName), --size <side>. It does not open it.
Json cmdNew(Session& s) {
    const fs::path path = fs::absolute(upath(s.args.positional.at(0)));
    std::error_code ec;
    if (fs::exists(path, ec) && !s.args.has("force")) fail(ustr(path) + " is there already (--force writes over it)");
    std::string sizeText = s.args.get("size", "128,128");
    if (sizeText.find(',') == std::string::npos) sizeText += "," + sizeText;  // (one number: a square, as the help has it)
    const std::vector<double> size = numbers(sizeText, 2, "--size");
    uint16_t era = 0;
    const std::string tileset = lower(s.args.get("tileset", "badlands"));
    bool found = false;
    for (uint16_t e = 0; e < 8; ++e)
        if (tileset == tilesetName(e)) era = e, found = true;
    if (!found) fail("--tileset must be badlands, platform, install, ashworld, jungle, desert, ice or twilight");
    const IsomTerrainTable* table = IsomTerrainTable::forEra(era);
    if (!table) fail("no terrain table for " + tileset);
    uint16_t terrain = 0;
    const std::string want = lower(s.args.get("terrain"));
    for (uint16_t i = table->terrainCount(); i >= 1; --i)
        if (table->isTerrain(i) && (want.empty() || lower(table->terrainName(i)) == want)) terrain = i;
    if (!terrain) fail("no terrain \"" + s.args.get("terrain") + "\" in " + tileset);
    Editor ed(s.mapData());
    std::string err;
    Json generated;
    if (s.args.has("generate")) {
        MeleeSettings m;
        m.era = era, m.size = int(size[0]);
        const std::string tmpl = lower(s.args.get("template", "melee"));
        if (tmpl != "melee" && tmpl != "scenario" && tmpl != "rpg") fail("--template must be melee, scenario or rpg");
        m.kind = tmpl == "rpg" ? 2 : tmpl == "scenario" ? 1 : 0;
        m.world = lower(s.args.get("world", "fields")) == "islands" ? 1 : 0;  // (an RPG)
        m.areas = std::clamp(std::stoi(s.args.get("areas", "10")), 3, 24);
        m.towns = std::clamp(std::stoi(s.args.get("towns", "3")), 1, 8);
        m.corridor = std::clamp(std::stoi(s.args.get("corridor", "4")), 3, 8);
        m.resources = s.args.has("resources");
        m.players = std::clamp(std::stoi(s.args.get("players", "4")), 2, kMeleeMaxPlayers);
        m.basesPerPlayer = std::clamp(std::stoi(s.args.get("bases", "4")), 2, 8);
        m.starts = std::clamp(std::stoi(s.args.get("starts", "2")), 1, kScenarioMaxStarts);  // (a scenario)
        m.bases = std::clamp(std::stoi(s.args.get("bases", "8")), 2, kScenarioMaxBases);
        m.chokeWidth = std::clamp(std::stoi(s.args.get("choke", "4")), 2, 8);
        m.rush = std::clamp(std::stoi(s.args.get("rush", "50")), 0, 100);
        m.openness = std::clamp(std::stoi(s.args.get("openness", "50")), 0, 100);
        m.height = std::clamp(std::stoi(s.args.get("height", "50")), 0, 100);
        m.water = std::clamp(std::stoi(s.args.get("water", "0")), 0, 25);
        m.waterCoast = s.args.has("coast");
        m.doodads = std::clamp(std::stoi(s.args.get("doodads", "67")), 0, 100);
        m.landScale = std::clamp(std::stoi(s.args.get("land-scale", "100")), 50, 200);
        m.edges = std::clamp(std::stoi(s.args.get("edges", "35")), 0, 100);
        m.detail = std::clamp(std::stoi(s.args.get("detail", "50")), 0, 100);
        m.roughness = std::clamp(std::stoi(s.args.get("roughness", "35")), 0, 100);
        m.symmetry = meleeSymmetries(m.players).front();
        for (MeleeSymmetry k : meleeSymmetries(m.players))
            if (lower(s.args.get("symmetry")) == lower(meleeSymmetryName(k))) m.symmetry = k;
        uint32_t seed = 12345;
        MeleePins pins;
        if (!parseMeleeSeedCode(s.args.get("generate", "12345"), seed, pins)) fail("--generate takes a seed (a number) or a seed code");
        MeleeResult r;
        if (!generateMelee(ed, m, seed, pins, r, err)) fail(err);
        generated = Obj()
                        .add("seed", meleeSeedCode(seed, pins))
                        .add("ok", r.ok)
                        .add("problem", r.problem)
                        .add("try", r.tries)
                        .add("rush_tiles", r.rushTiles)
                        .add("natural_tiles", r.naturalTiles)
                        .add("bases", r.bases)
                        .add("ramps", r.ramps)
                        .add("ramps_missed", r.rampsMissed)
                        .add("ground_areas", r.groundAreas)
                        .add("largest_area", double(r.largestArea))
                        .add("water", double(r.water))
                        .add("high", double(r.high))
                        .add("ms", r.ms);
    } else if (!ed.newMap(uint16_t(size[0]), uint16_t(size[1]), era, terrain, err)) {
        fail(err);
    }
    if (!ed.save(path, err)) fail(err);
    Obj out;
    out.add("map", ustr(path)).add("summary", summary(ed));
    if (s.args.has("generate")) out.add("generated", generated);
    return out;
}

Json cmdStatus(Session& s) {
    const Target t = resolve(s.args.positional.at(0));
    Obj o;
    o.add("map", ustr(t.map)).add("open", t.open);
    if (t.open) {
        const Work w = loadWork(t);
        for (const auto& f : w.info().fields) o.add(f.first, f.second);
        Json h = jarr();
        for (size_t i = 0; i < w.steps.size(); ++i)
            h.items.push_back(Obj().add("step", int(i)).add("change", double(w.steps[i].change)).add("what", w.steps[i].what).add("current", i == w.step));
        o.add("history", h);
    }
    return o;
}

// The map's other files (sounds and the like): the map file's as it was opened, with the files that `add-file` put
// in the working folder (files/, listed in files.json) in place of those of the same name.
// An added file in the working folder: a name in its folder files, never a path to another place.
fs::path storedFile(const Work& w, const std::string& stored) {
    if (stored.empty() || stored.find_first_not_of("0123456789.bin") != std::string::npos || stored.find("..") != std::string::npos) fail(ustr(w.dir / "files.json") + " is damaged");
    return w.dir / "files" / upath(stored);
}
std::vector<ArchiveFile> mapFiles(const Work& w) {
    std::vector<ArchiveFile> files;
    std::string err;
    if (!isChk(w.source)) {
        if (!readMapFiles(w.sourceCopy(), files, err)) fail(err);
        files.erase(std::remove_if(files.begin(), files.end(), [](const ArchiveFile& f) { return lower(f.name) == lower(kChkArchivePath); }), files.end());
    }
    std::error_code ec;
    if (!fs::exists(w.dir / "files.json", ec)) return files;
    const Json added = parseJson(readText(w.dir / "files.json"), "files.json");
    for (const Json& f : added.items) {
        const std::string name = f.str("name");
        files.erase(std::remove_if(files.begin(), files.end(), [&](const ArchiveFile& a) { return lower(a.name) == lower(name); }), files.end());
        if (!f.boolean("removed", false)) files.push_back({name, readBytes(storedFile(w, f.str("stored")))});
    }
    return files;
}

// The editor's map archive holds the map's files for an open map (its working step is a bare scenario), so the editor's
// sound logic sees them: the imported sounds are files of the map, not game sounds.
void loadMapFiles(Editor& ed, const Work& w) { ed.setArchiveFiles(mapFiles(w)); }

// campaign-build <folder> [--map <file> --outcomes <letters>] [--check]: the maps (or one copy) into the output folder,
// or only the checks.
Json cmdCampaignBuild(Session& s) {
    if (s.args.positional.empty()) fail("usage: stardraft-cli campaign-build <folder> [--map <file> --outcomes <A,B>] [--check]");
    Campaign c;
    std::string err;
    if (!c.load(upath(s.args.positional[0]), err)) fail(err);
    if (!s.dataOpen) openGameData(s.data, s.args.get("install")), s.dataOpen = true;
    CampaignVariant only;
    const bool one = s.args.has("map");
    if (one) {
        only.map = c.mapIndex(fs::absolute(upath(s.args.get("map"))));
        if (only.map < 0) only.map = c.mapIndex(upath(s.args.get("map")));
        if (only.map < 0) fail("the map is not in the campaign");
        std::vector<std::vector<int>> carried;
        if (!campaignCarried(s.data, c, carried, err)) fail(err);
        std::string letters;
        for (char ch : s.args.get("outcomes"))
            if (ch >= 'A' && ch <= 'Z') letters.push_back(ch);
        only.outcomes.assign(c.decisions.size(), -1);
        const auto& car = carried[size_t(only.map)];
        if (letters.size() != car.size()) fail("the map carries " + std::to_string(car.size()) + " scenario outcomes: give one letter for each (--outcomes)");
        for (size_t i = 0; i < car.size(); ++i) only.outcomes[size_t(car[i])] = letters[i] - 'A';
    }
    CampaignBuildReport report;
    const bool checkOnly = s.args.has("check");
    if (checkOnly && one) fail("--check takes no --map: it checks the whole campaign");
    const bool ok = checkOnly ? checkCampaign(s.data, c, report, err) : buildCampaign(s.data, c, report, err, one ? &only : nullptr);
    if (!ok && report.errors.empty()) fail(err);
    Json written = jarr(), errors = jarr(), warnings = jarr();
    for (const fs::path& f : report.written) written.items.push_back(jstr(ustr(f)));
    for (const std::string& e : report.errors) errors.items.push_back(jstr(e));
    for (const std::string& w : report.warnings) warnings.items.push_back(jstr(w));
    return Obj().add("output", ustr(c.outputFolder())).add("target", std::string(campaignTargetKey(c.target)))
        .add("built", !checkOnly && ok).add("written", written).add("errors", errors).add("warnings", warnings);
}

// import <project file> <parent folder> <name>: an EUD Editor 2 (.e2s) or euddraft (.eds, .edd) project into a new
// StarDraft project (roadmap R52), and what did and did not come in.
// import <project file> [--build <folder>]: only what the file holds, part by part (scanImport), and how each part comes
// over.
Json cmdImport(Session& s) {
    if (s.args.positional.size() == 1) {
        if (!s.dataOpen) openGameData(s.data, s.args.get("install")), s.dataOpen = true;
        ImportScan scan;
        std::string err;
        if (!scanImport(upath(s.args.positional[0]), s.data, scan, err, upath(s.args.get("build")))) fail(err);
        Json parts = jarr();
        for (const ImportPart& p : scan.parts) {
            Json d = jarr();
            for (const std::string& l : p.details) d.items.push_back(jstr(l));
            parts.items.push_back(Obj().add("id", p.id).add("count", p.count).add("way", p.way == ImportPart::Way::Native ? "native" : p.way == ImportPart::Way::Build ? "build" : "none")
                                      .add("needsBuild", p.needsBuild).add("why", p.why).add("details", d));
        }
        const auto u = [](const fs::path& p) { const auto s8 = p.u8string(); return std::string(s8.begin(), s8.end()); };
        return Obj().add("kind", scan.kind).add("version", scan.version).add("map", u(scan.map)).add("mapFound", scan.mapFound)
            .add("output", u(scan.output)).add("buildFolder", u(scan.buildFolder)).add("buildMatches", scan.buildMatches).add("parts", parts);
    }
    if (s.args.positional.size() < 3) fail("usage: stardraft-cli import <.e3s, .e2s, .eds or .edd> [<parent folder> <name>]");
    if (!s.dataOpen) openGameData(s.data, s.args.get("install")), s.dataOpen = true;
    EudProject pr;
    ImportReport rep;
    std::string err;
    // (--map <file>: the map, when the one that the project names is not there)
    ImportScan scan;
    if (!scanImport(upath(s.args.positional[0]), s.data, scan, err)) fail(err);
    ImportChoices choices = defaultChoices(scan);
    if (!s.args.get("map").empty()) choices.map = upath(s.args.get("map"));
    if (!importProject(scan, choices, upath(s.args.positional[1]), s.args.positional[2], s.data, pr, rep, err)) fail(err);
    Json in = jarr(), out = jarr();
    for (const std::string& l : rep.imported) in.items.push_back(jstr(l));
    for (const std::string& l : rep.notImported) out.items.push_back(jstr(l));
    const auto u8 = pr.file().u8string();
    return Obj().add("project", std::string(u8.begin(), u8.end()))
        .add("imported", in).add("notImported", out);
}

// add-file <map> <name in the map> <file> [--remove]: puts a file (a sound) into the map, or takes one out. It is
// not an undo step: it stays until `close`.
Json cmdAddFile(Session& s) {
    if (s.args.positional.size() < (s.args.has("remove") ? 2u : 3u)) fail("usage: stardraft-cli add-file <map> <name in the map> <file> | --remove");
    const Target t = resolve(s.args.positional[0]);
    Work w = loadWork(t);
    const std::string name = s.args.positional[1];
    std::error_code ec;
    Json list = jarr();
    if (fs::exists(w.dir / "files.json", ec)) list = parseJson(readText(w.dir / "files.json"), "files.json");
    std::vector<Json> kept;
    for (const Json& f : list.items) {
        if (lower(f.str("name")) != lower(name)) kept.push_back(f);
        else if (!f.str("stored").empty()) fs::remove(storedFile(w, f.str("stored")), ec);
    }
    list.items = kept;
    if (s.args.has("remove")) {
        list.items.push_back(Obj().add("name", name).add("removed", true));
    } else {
        const Bytes data = readBytes(upath(s.args.positional[2]));
        fs::create_directories(w.dir / "files");
        const std::string stored = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".bin";
        writeBytes(w.dir / "files" / stored, data);
        list.items.push_back(Obj().add("name", name).add("stored", stored));
    }
    const std::string text = jsonText(list) + "\n";
    writeBytes(w.dir / "files.json", Bytes(text.begin(), text.end()));
    w.savedChange = 0;  // the map now differs from the map file
    w.save();
    return Obj().add("name", name).add("removed", s.args.has("remove"));
}

Json cmdGet(Session& s) {
    const Target t = resolve(s.args.positional.at(0));
    Editor& ed = s.load(t);
    if (t.open) loadMapFiles(ed, loadWork(t));
    std::vector<std::string> parts(s.args.positional.begin() + 1, s.args.positional.end());
    if (parts.empty()) parts.push_back("summary");
    const int step = std::max(32, int(std::strtol(s.args.get("step", "128").c_str(), nullptr, 10)));
    Obj o = Obj(fileInfo(t));
    for (const std::string& p : parts) {
        if (p == "files" && t.open) {  // the working folder's, with the added ones
            Json a = jarr();
            for (const ArchiveFile& f : mapFiles(loadWork(t))) a.items.push_back(Obj().add("name", f.name).add("bytes", double(f.data.size())));
            o.add(p, a);
            continue;
        }
        if (p == "pathing") {
            o.add(p, pathingJson(ed));
            continue;
        }
        if (p == "distances") {
            o.add(p, distancesJson(ed));
            continue;
        }
        if (p == "fog" || p == "terrain-protection") {
            Json rows = jarr();
            const auto mask = p == "fog" ? ed.fogMask() : ed.protectedTiles();
            for (size_t y = 0; y < ed.height(); ++y) {
                Json row = jarr();
                for (size_t x = 0; x < ed.width(); ++x) {
                    const size_t i = y * ed.width() + x;
                    row.items.push_back(jnum(i < mask.size() ? mask[i] : 0));
                }
                rows.items.push_back(std::move(row));
            }
            o.add(p, rows);
            continue;
        }
        if (p == "walk") {
            o.add(p, walkJson(ed));
            continue;
        }
        if (p == "triggers" && s.args.has("find")) {  // the classic triggers that have the text
            o.add(p, filterTriggers(getWhat(ed, p, step, false), s.args.get("find")));
            continue;
        }
        o.add(p, getWhat(ed, p, step, s.args.has("all")));
    }
    return o;
}

Json cmdApply(Session& s) {
    if (s.args.positional.size() < 2) fail("usage: stardraft-cli apply <map> <ops.json | - | '[...]'>");
    const Target t = resolve(s.args.positional[0]);
    Work w = loadWork(t);
    if (s.args.has("expect")) {
        const uint64_t expect = std::strtoull(s.args.get("expect").c_str(), nullptr, 10);
        if (expect != w.change()) fail("the map changed: its change is " + std::to_string(w.change()) + ", not " + std::to_string(expect) + " (run `get` again)");
    }
    const std::string src = s.args.positional[1];
    std::string text;
    if (src == "-") {
        if (s.serving) fail("\"-\" (stdin) is not a source in a request: put the operations in \"ops\"");
        text.assign(std::istreambuf_iterator<char>(std::cin), {});
    }
    else if (!src.empty() && (src[0] == '[' || src[0] == '{')) text = src;
    else text = readText(upath(src));
    const Json doc = parseJson(text, "the operations");
    const Json* ops = doc.type == Json::Type::Array ? &doc : doc.get("ops");
    if (!ops || ops->type != Json::Type::Array) fail("the operations must be a list, or an object with \"ops\": [...]");

    Editor& ed = s.load(t);
    if (t.open) loadMapFiles(ed, w);
    const Json* opt = doc.type == Json::Type::Object ? doc.get("options") : nullptr;
    if (opt) {
        ed.setAllowIllegalUnits(opt->boolean("units_anywhere", false));
        ed.setAllowStacking(opt->boolean("stacking", false));
        ed.setResourceDistance(opt->boolean("resource_distance", true));
        // The symmetry of the edits (the editor's Symmetry tool): mirrors, and turns (1: none, 2: a half turn...).
        int mirrors = 0;
        if (const Json* m = opt->get("mirrors")) {
            if (m->type != Json::Type::Array) fail("options.mirrors must be a list");
            for (const Json& v : m->items) {
                if (v.type != Json::Type::String) fail("options.mirrors: names, as left_right");
                const std::string n = lower(v.s);
                if (n == "left_right") mirrors |= Mirror::LeftRight;
                else if (n == "top_bottom") mirrors |= Mirror::TopBottom;
                else if (n == "diagonal") mirrors |= Mirror::Diagonal;
                else if (n == "anti_diagonal") mirrors |= Mirror::AntiDiagonal;
                else if (n == "iso_diagonal") mirrors |= Mirror::IsoDiagonal;
                else if (n == "iso_anti_diagonal") mirrors |= Mirror::IsoAntiDiagonal;
                else fail("options.mirrors: left_right, top_bottom, diagonal, anti_diagonal, iso_diagonal or iso_anti_diagonal");
            }
        }
        ed.setMirrors(mirrors);
        ed.setTurns(opt->integer("turns", 1));
        ed.setIsoTurns(opt->boolean("iso_turns", false)), ed.setStableTurns(opt->boolean("stable_turns", false));  // (Isometric rotation, Stable rotation)
        if (opt->get("turn_scale")) ed.setTurnScale(opt->integer("turn_scale", 0));  // (0 Map, 1 Isometric, 2 Tile)
    }
    const Bytes before = ed.chk().serialize();
    const std::string beforeProtection = Editor::protectedTilesText(ed.protectedTiles(), ed.width(), ed.height());
    std::vector<ClassicAiScript> ai;  // (only trigger operations need them)
    for (const Json& op : ops->items)
        if (op.str("op").find("trigger") != std::string::npos) {
            ai = loadClassicAiScripts(s.data);
            break;
        }
    Json results = jarr();
    for (size_t i = 0; i < ops->items.size(); ++i) {
        const Json& op = ops->items[i];
        try {
            if (op.type != Json::Type::Object) fail("an operation must be an object");
            results.items.push_back(applyOp(ed, op, ai));
        } catch (const std::exception& e) {
            fail("op " + std::to_string(i) + " (" + op.str("op", "?") + "): " + e.what() + "; nothing was changed");
        }
    }
    s.timer.step("apply");
    const Bytes after = ed.chk().serialize();
    const std::string protection = Editor::protectedTilesText(ed.protectedTiles(), ed.width(), ed.height());
    const bool changed = after != before || protection != beforeProtection;
    // A managed editor applies the exact scenario and mask to its live document after checking its revision.
    // Stage without adding a working-copy undo step or running the file-save conversions.
    if (s.args.has("stage")) {
        if (changed && !s.args.has("dry-run")) writeBytes(upath(s.args.get("stage")), after);
        return Obj().add("changed", changed).add("dry_run", s.args.has("dry-run"))
            .add("results", results).add("protection", protection);
    }
    if (changed && !s.args.has("dry-run")) {
        std::error_code ec;
        for (size_t i = w.step + 1; i < w.steps.size(); ++i) fs::remove(w.stepFile(i), ec);  // the redo steps go
        w.steps.resize(w.step + 1);
        std::string what = s.args.get("label");
        if (what.empty())
            for (const Json& op : ops->items) what += (what.empty() ? "" : ", ") + op.str("op");
        w.steps.push_back({w.nextChange++, what, protection});
        w.step = w.steps.size() - 1;
        writeBytes(w.current(), after);
        w.save();
        s.timer.step("write the step");
    }
    return Obj().add("changed", changed).add("dry_run", s.args.has("dry-run")).add("results", results).add("change", double(w.change())).add("modified", w.modified());
}

Json cmdUndoRedo(Session& s, bool undo) {
    const Target t = resolve(s.args.positional.at(0));
    Work w = loadWork(t);
    const int n = std::max(1, int(std::strtol(s.args.get("steps", "1").c_str(), nullptr, 10)));
    for (int i = 0; i < n; ++i) {
        if (undo ? w.step == 0 : w.step + 1 >= w.steps.size()) {
            if (i == 0) fail(undo ? "nothing to undo" : "nothing to redo");
            break;
        }
        w.step += undo ? -1 : 1;
    }
    w.save();
    return Obj().add("step", w.steps[w.step].what).add("change", double(w.change())).add("modified", w.modified());
}

// The start locations that StarCraft needs, before a save or a build (the editor asks Place them, Save anyway or Cancel):
// refused while some are missing, unless `--anyway`.
void checkStartLocations(Session& s, const Editor& ed) {
    if (s.args.has("anyway")) return;
    const std::vector<std::string> problems = ed.startLocationProblems();
    if (problems.empty()) return;
    std::string text = "StarCraft will not start this map:";
    for (const std::string& p : problems) text += " " + p + ";";
    fail(text + " add the op place_start_locations, or use --anyway");
}

Json cmdSave(Session& s) {
    const Target t = resolve(s.args.positional.at(0));
    Work w = loadWork(t);  // (first: a map that is not open gives that error)
    Editor& ed = s.load(t);
    checkStartLocations(s, ed);
    const fs::path dst = s.args.has("to") ? fs::absolute(upath(s.args.get("to"))) : w.source;
    const bool toSource = samePath(dst, w.source);
    if (toSource && fileStamp(w.source) != w.stamp && !s.args.has("force"))
        fail(ustr(w.source) + " changed after `open` (another program saved it): `save --force` writes over it, or `save --to` "
             "writes another file");
    // The map's other files (sounds and the like) come from the map file as it was opened. With map layers (made in the
    // editor): the ops' changes go into the Background, so that the layers make this map (Editor::foldEditsIntoLayers).
    std::vector<ArchiveFile> files = isChk(dst) ? std::vector<ArchiveFile>{} : mapFiles(w);
    const char* layers = nullptr;
    const bool hasLayers = std::any_of(files.begin(), files.end(), [](const ArchiveFile& f) { return f.name == kLayersFile; });
    if (hasLayers && w.change() != w.steps[0].change) {  // (no change since `open`: the files as they are)
        Editor before(s.data);
        std::string err;
        if (before.open(w.sourceCopy(), err)) {
            const Editor::LayerFold fold = ed.foldEditsIntoLayers(before, files);
            layers = fold == Editor::LayerFold::Kept ? "kept" : fold == Editor::LayerFold::Flattened ? "flattened" : nullptr;
        }
    }
    if (ed.isProtectedMap()) fail("The map is protected: StarDraft does not save it (" + ed.mapProtection() + ")");
    const Bytes chk = ed.savedChk();  // (the working copy, with the slots the game reads: Editor::gameSlots)
    if (isChk(dst)) {
        if (w.steps[w.step].protection && ed.hasProtectedTiles())
            fail("a .chk file cannot store protected terrain; save the working map to .scx or .scm");
        writeBytes(dst, chk);
    } else {
        if (const auto& protection = w.steps[w.step].protection) {
            const auto prior = std::find_if(files.begin(), files.end(),
                [](const ArchiveFile& f) { return f.name == kMapSettingsFile; });
            if (prior != files.end()) ed.setArchiveFiles({*prior});
            ed.setMapValue("ProtectedTerrain", protection->empty() ? std::nullopt
                : std::optional<Settings::Value>(*protection), false);
            std::erase_if(files, [](const ArchiveFile& f) { return f.name == kMapSettingsFile; });
            if (const auto* data = ed.archiveFile(kMapSettingsFile)) files.push_back(*data);
        }
        std::string err;
        if (!writeMap(dst, chk, files, err)) fail(err);
    }
    if (toSource) {
        w.savedChange = w.change();
        w.stamp = fileStamp(w.source);
        w.save();
    }
    Obj o;
    o.add("saved", ustr(dst)).add("change", double(w.change())).add("modified", w.modified());
    if (layers) o.add("layers", std::string(layers));
    return o;
}

Json cmdClose(Session& s) {
    const Target t = resolve(s.args.positional.at(0));
    Work w = loadWork(t);
    if (w.modified() && !s.args.has("discard")) fail("the map has changes that are not saved: `save` it, or `close --discard`");
    // work.json goes last: until then the folder is still an open map, and close can be run again.
    auto remove = [](const fs::path& p) {
        std::error_code ec;
        fs::remove(p, ec);
        if (ec) fail("could not remove " + ustr(p) + ": " + ec.message());
    };
    for (size_t i = 0; i < w.steps.size(); ++i) remove(w.stepFile(i));
    std::error_code ec;
    if (fs::exists(w.dir / "files.json", ec)) {
        for (const Json& f : parseJson(readText(w.dir / "files.json"), "files.json").items)
            if (!f.str("stored").empty()) remove(storedFile(w, f.str("stored")));
        if (fs::exists(w.dir / "files", ec)) remove(w.dir / "files");
        remove(w.dir / "files.json");
    }
    remove(w.sourceCopy());
    remove(w.dir / "steps");
    remove(w.dir / "work.json");
    remove(w.dir);
    return Obj().add("closed", ustr(t.map));
}

Json cmdRender(Session& s) {
    const Target t = resolve(s.args.positional.at(0));
    const std::string out = s.args.get("out", s.args.get("o"));
    if (out.empty()) fail("render needs -o <file.png>");
    Editor& ed = s.load(t);
    RenderOptions o;
    const double mapW = ed.width() * 32.0, mapH = ed.height() * 32.0;
    o.left = 0, o.top = 0, o.right = mapW, o.bottom = mapH;
    const bool hasZoom = s.args.has("zoom");
    if (hasZoom) o.zoom = numbers(s.args.get("zoom"), 1, "--zoom")[0];
    std::optional<std::vector<double>> size;
    if (s.args.has("size")) size = numbers(s.args.get("size"), 2, "--size");
    if (s.args.has("area")) {
        const std::vector<double> a = numbers(s.args.get("area"), 4, "--area");
        o.left = std::min(a[0], a[2]), o.top = std::min(a[1], a[3]), o.right = std::max(a[0], a[2]), o.bottom = std::max(a[1], a[3]);
        if (o.right <= o.left || o.bottom <= o.top) fail("--area is empty");
    } else if (s.args.has("center")) {
        const std::vector<double> c = numbers(s.args.get("center"), 2, "--center");
        const double w = size ? (*size)[0] : 1024, h = size ? (*size)[1] : 768;
        const double z = hasZoom ? o.zoom : 1;
        o.left = c[0] - w / z / 2, o.top = c[1] - h / z / 2, o.right = c[0] + w / z / 2, o.bottom = c[1] + h / z / 2;
        size.reset();
    }
    if (size) o.zoom = std::min((*size)[0] / (o.right - o.left), (*size)[1] / (o.bottom - o.top));
    else if (!hasZoom && !s.args.has("center")) o.zoom = std::min(1.0, 1024.0 / std::max(o.right - o.left, o.bottom - o.top));
    if (!std::isfinite(o.zoom) || o.zoom <= 0 || o.zoom > 8) fail("the zoom must be more than 0 and at most 8 (--zoom, or --size for the area)");
    const std::string graphics = s.args.get("graphics", "sd");
    if (graphics != "sd" && graphics != "hd") fail("--graphics must be sd or hd");
    o.hd = graphics == "hd";
    o.units = !s.args.has("no-units");
    o.sprites = !s.args.has("no-sprites");
    o.locations = s.args.has("locations");
    o.grid = int(std::strtol(s.args.get("grid", "0").c_str(), nullptr, 10));
    if (o.grid > 0 && o.grid * o.zoom < 24) fail("--grid " + std::to_string(o.grid) + " is too dense at this zoom");
    const Image img = render(ed, o);
    s.timer.step("render");
    if (!writePng(fs::absolute(upath(out)), img)) fail("cannot write " + out);
    s.timer.step("write the PNG");
    return Obj()
        .add("file", ustr(fs::absolute(upath(out))))
        .add("width", img.width)
        .add("height", img.height)
        .add("area", [&] {
            Json a = jarr();
            for (double v : {o.left, o.top, o.right, o.bottom}) a.items.push_back(jnum(v));
            return a;
        }())
        .add("zoom", o.zoom)
        .add("graphics", graphics)
        .add("note", "a picture pixel (px, py) is map pixel (area left + px / zoom, area top + py / zoom)");
}

const char* kOps = R"OPS([
  {"op": "place_unit", "params": {"type": "id or name", "player": "1-12 (12: neutral)", "x": "px", "y": "px", "correct": "bool, default true: move to the nearest place where it fits"}, "result": {"serial": "the new unit's id", "x": "px", "y": "px"}},
  {"op": "move_units", "params": {"units": "[serial] (or unit_indices: [index])", "dx": "px", "dy": "px", "x": "px (instead of dx: the first unit goes there)", "y": "px", "correct": "bool, default true"}},
  {"op": "delete_units", "params": {"units": "[serial]"}},
  {"op": "set_units", "params": {"units": "[serial]", "player": "1-12", "hp": "0-100 %", "shields": "0-100 %", "energy": "0-100 %", "resources": "number", "hangar": "number"}},
  {"op": "replace_units", "params": {"from": "unit type", "to": "unit type"}},
  {"op": "place_doodad", "params": {"doodad": "id (get doodad-types)", "x": "px (center)", "y": "px", "check_terrain": "bool, default true"}, "result": {"index": "the new doodad's index"}},
  {"op": "move_doodad", "params": {"doodad": "index", "x": "px", "y": "px", "check_terrain": "bool, default true"}, "result": {"index": "its new index (it goes to the end)"}},
  {"op": "delete_doodads", "params": {"doodads": "[index]"}},
  {"op": "place_sprite", "params": {"sprite": "sprites.dat id", "x": "px", "y": "px", "player": "1-12"}},
  {"op": "move_sprite", "params": {"sprite": "index", "x": "px", "y": "px"}},
  {"op": "delete_sprites", "params": {"sprites": "[index]"}},
  {"op": "paint_terrain", "params": {"terrain": "id or name (get terrains)", "points": "[[x, y], ...] px: one brush stroke (the way between them is painted too)", "brush": {"shape": "diamond | square | circle", "size": "in diamonds (128x64 px), default 1"}}},
  {"op": "paint_area", "params": {"terrain": "id or name", "area": "[left, top, right, bottom] px", "shape": "rect | diamond | ellipse"}},
  {"op": "remix_terrain", "params": {"area": "[left, top, right, bottom] px", "shape": "rect | diamond | ellipse", "reference": "optional [left, top, right, bottom] px", "seed": "unsigned 32-bit integer, default 1", "mode": "auto | isometric | tiles"}},
  {"op": "protect_terrain", "params": {"area": "[left, top, right, bottom] px", "shape": "rect | diamond | ellipse", "protected": "bool, default true"}},
  {"op": "set_fog", "params": {"area": "[left, top, right, bottom] px", "shape": "rect | diamond | ellipse", "players": "[1-8]", "unexplored": "bool, default true"}},
  {"op": "fill_terrain", "params": {"terrain": "id or name", "x": "px", "y": "px"}},
  {"op": "replace_terrain", "params": {"from": "terrain", "to": "terrain", "area": "[left, top, right, bottom] px (default: the whole map)", "shape": "rect | diamond | ellipse"}},
  {"op": "place_tiles", "params": {"tiles": "[x0, y0, x1, y1] in tiles, inclusive", "value": "tile value (group << 4 | subtile)"}},
  {"op": "fix_pockets", "params": {"closed_passages": "bool, default false: also the closed passages where it is safe (no unit near, 256 minitiles at most; the op fails if a way from a start location to another one or to a resource gets longer)"}, "result": {"changed": "tiles whose walkable minitiles of a pocket (or closed passage) are not walkable now", "left": "pockets (and closed passages, with closed_passages) left: get <map> pathing", "tiles_left": "tiles that were not fixed (under a doodad, or no tile fits)", "units_removed": "number", "doodads_removed": "number"}},
  {"op": "create_location", "params": {"area": "[left, top, right, bottom] px", "name": "text"}, "result": {"location": "its number"}},
  {"op": "set_location", "params": {"location": "number", "name": "text", "area": "[left, top, right, bottom] px", "excluded_elevations": "bits: 1 low, 2 medium, 4 high ground, 8 low, 16 medium, 32 high air"}},
  {"op": "delete_location", "params": {"location": "number"}},
  {"op": "set_player", "params": {"player": "1-12", "controller": "human | computer | rescue | neutral | closed | inactive | 0-255", "race": "zerg | terran | protoss | user_select | random | 0-255", "force": "1-4 (players 1-8)", "color": "a color name, 0-255, random or choice (players 1-8)"}},
  {"op": "set_force", "params": {"force": "1-4", "name": "text", "allies": "bool", "allied_victory": "bool", "shared_vision": "bool", "random_start": "bool"}},
  {"op": "set_scenario", "params": {"name": "text", "description": "text"}},
  {"op": "add_trigger", "params": {"trigger": {"players": "[1-8 or group names]", "conditions": "[{type, ...params}] (see trigger-types; none: Always)", "actions": "[{type, ...params}]", "disabled": "bool"}, "at": "index (default: the end)"}, "result": {"index": "its index"}},
  {"op": "add_triggers", "params": {"triggers": "[trigger, ...] (as add_trigger's)"}},
  {"op": "set_trigger", "params": {"index": "number", "trigger": "as add_trigger's"}},
  {"op": "delete_trigger", "params": {"index": "number"}},
  {"op": "move_trigger", "params": {"index": "number", "to": "number"}},
  {"op": "set_briefings", "params": {"briefings": "[{players, actions: [{type: wait | play_wav | text | objectives | show_portrait | hide_portrait | speaking_portrait | transmission | skip_tutorial, text, time (ms), wav, wav_time, slot (1-4), unit, modifier}]}] (all of them)"}},
  {"op": "add_briefing", "params": {"players": "[...]", "actions": "[...] as set_briefings"}},
  {"op": "set_unit_settings", "params": {"unit": "type", "hit_points": "number", "shields": "number", "armor": "number", "build_time": "frames", "minerals": "number", "gas": "number", "name": "text (the unit's name in this map)", "use_default": "bool", "available": "bool (for all players)", "players": "{\"1\": true|false|null (null: the default), ...}"}},
  {"op": "set_upgrade_settings", "params": {"upgrade": "id or name", "minerals": "", "minerals_per_level": "", "gas": "", "gas_per_level": "", "time": "frames", "time_per_level": "", "use_default": "bool", "max_level": "number", "start_level": "number", "players": "{\"1\": {max_level, start_level} | null}"}},
  {"op": "set_tech_settings", "params": {"tech": "id or name", "minerals": "", "gas": "", "time": "frames", "energy": "", "use_default": "bool", "available": "bool", "researched": "bool", "players": "{\"1\": {available, researched} | null}"}},
  {"op": "resize_map", "params": {"width": "tiles", "height": "tiles", "tileset": "badlands | platform | install | ashworld | jungle | desert | ice | twilight", "shift_x": "tiles", "shift_y": "tiles", "fill": "terrain for new ground"}},
  {"op": "set_switch_name", "params": {"switch": "1-256", "name": "text (\"\" takes the name away)"}, "result": {"changed": "bool"}},
  {"op": "set_string", "params": {"string": "id (get strings)", "text": "text"}, "result": {"changed": "bool"}},
  {"op": "add_sound", "params": {"path": "sound\\x.wav: a game sound the map plays by its path"}, "result": {"added": "bool (false: a file of the map with that name, or it is listed)"}},
  {"op": "remove_sound", "params": {"path": "as add_sound"}, "result": {"removed": "bool"}},
  {"op": "decorate", "params": {"level": "few | some | many (default some), or a number: the tiles between the doodads", "spacing": "tiles between the doodads (as a number for level)", "doodads": "[doodad id] (default: the palette's doodads that take tiles)", "area": "[left, top, right, bottom] px (default: the map)", "seed": "number", "clear_bases": "bool, default true: none within 256 px (each way) of a start location, mineral field or geyser", "keep_clear": "[[left, top, right, bottom], ...] px: no doodad covers them", "filter": "{walk: [all | part | none], buildable, blocks_view, cover, overlay, overlay_unit: any | only | never, max_size: tiles (0: no limit)}: the doodads by the flags of their tiles", "where": "anywhere | near-edges | away-from-edges | unwalkable (default anywhere): the edges of walkable ground", "edge_tiles": "number 1-16, default 2: near-edges at most, away-from-edges at least this far", "clear_starts": "tiles kept clear round each start location (0-16)", "clear_resources": "tiles kept clear round each resource (0-16)"}, "result": {"placed": "number", "doodads": "number: the doodads that passed the filter"}},
  {"op": "spray_units", "params": {"types": "[unit type]", "player": "1-12", "x": "px", "y": "px", "radius": "px", "count": "number", "seed": "number"}, "result": {"placed": "number"}},
  {"op": "spray_doodads", "params": {"doodads": "[doodad id]", "x": "px", "y": "px", "radius": "px", "count": "number", "seed": "number", "check_terrain": "bool, default true"}, "result": {"placed": "number"}},
  {"op": "spray_sprites", "params": {"sprites": "[sprites.dat id]", "player": "1-12", "x": "px", "y": "px", "radius": "px", "count": "number", "seed": "number", "grid": "px snap of each sprite, 0: none"}, "result": {"placed": "number"}},
  {"op": "spray_terrain", "params": {"terrain": "id or name", "x": "px", "y": "px", "brush": "as paint_terrain", "dabs": "number, default 1", "seed": "number"}},
  {"op": "reroll_terrain", "params": {"x": "px", "y": "px", "brush": "as paint_terrain", "seed": "number"}, "result": {"changed": "number"}},
  {"op": "place_base", "params": {"x": "px: the town hall's center", "y": "px", "side": "left | right | top | bottom: where the mineral fields go (default left)", "minerals": "number of mineral fields, default 8", "geysers": "0-2, default 1", "player": "1-8: also a start location at (x, y) (optional)"}, "result": {"units": "[{serial, type, x, y}]", "placed": "number, with the mirror images"}},
  {"op": "place_ramp", "params": {"x": "px: a point on a cliff edge between high and low ground", "y": "px", "radius": "px to look in, default 256", "doodads": "[doodad id] (default: all that fit)"}, "result": {"doodad": "the ramp's doodad id", "x": "px (center)", "y": "px", "index": "the new doodad's index", "area": "its tiles, px"}},
  {"op": "replace_doodads", "params": {"doodads": "[index]", "to": "doodad id", "check_terrain": "bool, default true"}, "result": {"replaced": "number"}},
  {"op": "replace_sprites", "params": {"sprites": "[index]", "to": "sprites.dat id"}, "result": {"replaced": "number"}},
  {"op": "place_map_revealers", "params": {"players": "[1-8]", "spacing": "tiles between the revealers, default 8"}, "result": {"placed": "number"}},
  {"op": "remove_map_revealers", "result": {"removed": "number"}},
  {"op": "place_start_locations", "result": {"placed": "number: the start locations that StarCraft needs and the map lacks"}},
  {"op": "link_units", "params": {"units": "[serial, serial]: two add-ons or a nydus pair"}},
  {"op": "copy_units", "params": {"units": "[serial]"}, "result": {"copied": "number"}},
  {"op": "cut_units", "params": {"units": "[serial]"}, "result": {"cut": "number"}},
  {"op": "paste_units", "params": {"x": "px (the group's center)", "y": "px", "player": "1-12: the owner of the pasted units (optional)", "correct": "bool, default true"}, "result": {"pasted": "number"}},
  {"op": "duplicate_units", "params": {"units": "[serial] (optional: copied first)", "x": "px", "y": "px", "player": "optional", "correct": "bool, default true"}, "result": {"pasted": "number"}},
  {"op": "copy_terrain", "params": {"area": "[left, top, right, bottom] px", "shape": "rect | diamond | ellipse", "units": "bool: the units in it too", "doodads": "bool: the doodads in it too"}},
  {"op": "paste_terrain", "params": {"x": "px (the clipboard's top-left corner, snapped)", "y": "px", "correct": "bool, default true"}, "result": {"pasted": "bool"}},
  {"op": "copy_players", "params": {"from": "a map file: its players and forces replace this map's"}}
])OPS";

const char* kUsage = R"USAGE(stardraft-cli: edit StarCraft: Remastered maps without a window.

  stardraft-cli new <map> [--size w,h] [--tileset name] [--terrain name] [--force]
                                            a new map file (default 128x128 badlands, the first terrain)
  stardraft-cli new <map> --generate <seed> [--players 2-4] [--bases n] [--rush|--openness|--height 0-100] [--water 0-25]
                       [--coast] [--doodads 0-100] [--land-scale 50-200] [--edges|--detail|--roughness 0-100]
                       [--template melee|scenario|rpg] [--starts 1-8] [--choke 2-8] (a scenario: --bases 2-16 in all)
                       (an RPG: [--world fields|islands] [--areas 3-24] [--towns 1-8] [--corridor 3-8] [--resources])
                       [--symmetry name] [--size n]   a generated Melee map (JSON: its numbers)
  stardraft-cli open <map>                  make the working folder <map>.work (the map file does not change)
  stardraft-cli status <map>                the working folder: change number, undo and redo steps, history
  stardraft-cli get <map> [part...]         JSON: summary (default), units, doodads, sprites, locations, players,
                                            forces, terrain [--step px], terrains, unit-types, doodad-types,
                                            triggers, briefings, files, unit-settings, upgrade-settings, distances,
                                            tech-settings ([--all]: also those that use the game's values),
                                            switches, strings, sounds, pathing, walk (the ground per minitile)
  stardraft-cli apply <map> <ops>           apply operations (a file, - for stdin, or JSON text) as one undo step
                    [--expect <change>] [--dry-run] [--label <text>]
  stardraft-cli undo <map> [--steps n]      go back one step (or n)
  stardraft-cli redo <map> [--steps n]
  stardraft-cli render <map> -o <file.png>  a picture of the map, or part of it:
                    [--area l,t,r,b (map pixels) | --center x,y (map pixels) [--size w,h]] [--zoom z] [--size w,h]
                    [--graphics sd|hd (default sd; hd: StarCraft: Remastered's files)]
                    [--grid px] [--locations] [--no-units] [--no-sprites]
  stardraft-cli import <file> <folder> <name> an EUD Editor 2 (.e2s) or euddraft (.eds) project into a new project
                    [--map <file>]             the map, when the one that the project names is not there
  stardraft-cli add-file <map> <name> <file> put a file (a sound: sound\\x.wav) into the map; --remove takes one out
  stardraft-cli dynamic-compile <map> <source.l> --out <new map> [--text] [--runner-only]
                                            dynamic triggers: a LangUMS program compiled after the classic triggers
  stardraft-cli dynamic-text <map> [--all]  the map's dynamic triggers (or all its triggers) as classic trigger text
  stardraft-cli pathing-repair <map> <empty staging folder> <options.json>
                                            find the few tiles that join split mining regions, and write the repaired map
  stardraft-cli check <map | project>       the checks of a save and a build (start locations, scripts, triggers)
  stardraft-cli save <map> [--to <path>] [--anyway]    write the map (.scm, .scx or .chk)
  stardraft-cli close <map> [--discard]     remove the working folder
  stardraft-cli ops                         the operations that apply takes, with their parameters
  stardraft-cli skill                       the skill for AI agents (Markdown): how to use stardraft-cli
  stardraft-cli feedback "<text>" [--dry-run]    send feedback to the developers (a GitHub issue)
  stardraft-cli trigger-types               the trigger conditions and actions, with their parameters
  stardraft-cli trigger-blocks              the EUD trigger blocks, with their values' types (for the help pages)
  stardraft-cli project-new <folder> <name> <map>  an EUD project (its map is copied in)
  stardraft-cli project <project> [--section n]    the project's scripts, flags and sections (or one section's lines)
  stardraft-cli project-apply <project> <ops>      add_script, link_script, remove_section, move_script, set_section,
                                                   set_plugin, set_flags, set_output (saved when all of them work)
  stardraft-cli project-build <project>            the Build: the generated files, the map, then euddraft (JSON result)
  stardraft-cli project-triggers <project> [--path 2.0]  the EUD triggers (the blocks), or one node
  stardraft-cli project-triggers-apply <project> <ops>   add_folder, add_trigger, add_variable, set_node, delete_node,
                                                   move_node, add_block, set_block, delete_block (saved when all work)
  stardraft-cli project-data <project> [table | strings] [--entry n] [--index n]
                                                   the Data workspace: the tables, a table's fields or an entry's values
  stardraft-cli project-data-apply <project> <ops> set_field, reset_field, set_string, reset_string (all or none)
  stardraft-cli ai-blocks                          the AI scripts workspace's blocks (for the help pages)
  stardraft-cli ai-templates                       the AI scripts workspace's ready-made blocks, as an aiscripts.json
                                                   (one script for each: id T000, ...; copy their blocks into a project's)
)USAGE" MCP_USAGE R"USAGE(  stardraft-cli serve                       requests on stdin, one JSON line each: {"argv": [...], "ops": ...}

Positions are map pixels (a tile is 32 px). Players are 1-12, forces 1-4, locations by their number.
<map> is the map file, or its working folder. After `open`, get, apply and render work on the working copy.
Options: --install <StarCraft folder> (else STARDRAFT_INSTALL, the editor's setting, the usual folders), --timing,
--mod <folder> (a StarCraft: Remastered mod: the map has its units, by name or number).
Every command writes one JSON object: {"ok": true, ...} or {"ok": false, "error": "..."} (exit code 1).
)USAGE";

}  // namespace

#ifdef STARDRAFT_SIMULATION
#include "simulate.inc"  // simulate-mining, simulate-combat (experimental)
#endif

#include "project.inc"
#include "data.inc"
#include "triggers.inc"
#include "dynamic.inc"  // dynamic-compile, dynamic-text

// The options and the positional words of one command line (also of a serve request's "argv").
static void parseCommandLine(const std::vector<std::string>& argv, Args& args) {
    bool words = false;  // after "--": all words are positional (a feedback text that starts with "-")
    for (size_t i = 1; i < argv.size(); ++i) {
        const std::string& a = argv[i];
        if (a == "--" && !words) {
            words = true;
        } else if (!words && a.size() > 1 && a[0] == '-' && a != "-") {
            std::string name = a.substr(a[1] == '-' ? 2 : 1);
            if (const size_t eq = name.find('='); eq != std::string::npos) {
                args.options[name.substr(0, eq)] = name.substr(eq + 1);
            } else if (isFlag(name)) {
                args.options[name] = "";
            } else {
                if (i + 1 >= argv.size()) fail("--" + name + " needs a value");
                args.options[name] = argv[++i];
            }
        } else if (args.command.empty()) {
            args.command = a;
        } else {
            args.positional.push_back(a);
        }
    }
}

// The ready-made blocks of the AI scripts workspace (from the game's melee scripts): an aiscripts.json with a script for
// each (its id T000, T001, ...; its name the block's title; flags 1 when it needs a location).
static Json cmdAiTemplates(const GameData& data) {
    namespace ai = stardraft::aiscript;
    std::string err;
    std::vector<ai::Script> melee;
    const std::vector<ai::Entry> entries = ai::gameEntries(data);
    for (const char* id : {"TMCx", "ZMCx", "PMCx"})
        for (const ai::Entry& e : entries)
            if (e.id == id) {
                ai::Script sc;
                if (ai::decodeGame(data, e, sc, err)) melee.push_back(std::move(sc));
            }
    ai::Project p;
    Json from = jarr();
    for (const ai::Template& t : ai::templates(melee)) {
        char id[8];
        std::snprintf(id, sizeof id, "T%03d", int(p.scripts.size()) % 1000);
        p.scripts.push_back({id, t.title, ai::usesLocation(t.nodes) ? 1u : 0u, t.nodes});
        from.items.push_back(jstr(t.from));
    }
    return Obj().add("aiscripts", parseJson(p.text(), "the ready-made blocks")).add("from", from);
}

// The AI scripts workspace's blocks, for the help pages (tools/ai_help_pages.py): the game's commands (name, sentence,
// values and their kinds, group, condition) and the blocks that hold blocks.
static Json cmdAiBlocks() {
    namespace ai = stardraft::aiscript;
    auto kind = [](ai::Param p) -> const char* {
        switch (p) {
        case ai::Param::Byte: case ai::Param::Word: case ai::Param::Dword: return "number";
        case ai::Param::Block: return "block";
        case ai::Param::Unit: case ai::Param::Building: case ai::Param::Military: return "unit";
        case ai::Param::Upgrade: return "upgrade";
        case ai::Param::Tech: return "technology";
        case ai::Param::Compare: return "comparison";
        case ai::Param::Player: return "player";
        case ai::Param::Priority: return "priority";
        case ai::Param::Order: return "order";
        case ai::Param::Percent: return "chance";
        case ai::Param::Frames: return "time";
        case ai::Param::Text: return "text";
        case ai::Param::Then: case ai::Param::IdleOptions:
        case ai::Param::Choice: case ai::Param::Choice16: return "choice";
        case ai::Param::Players: return "players";
        case ai::Param::Units: return "unit";
        case ai::Param::Place: return "place";
        }
        return "number";
    };
    const std::vector<uint8_t>& conds = ai::conditions();
    Json cmds = jarr();
    for (const ai::CommandInfo& c : ai::commands()) {
        if (!*c.name) continue;
        Json ps = jarr();
        for (const ai::ParamInfo& p : c.params) ps.items.push_back(Obj().add("name", p.name).add("kind", kind(p.type)));
        const bool cond = std::find(conds.begin(), conds.end(), c.op) != conds.end();
        cmds.items.push_back(Obj().add("op", double(c.op)).add("name", c.name).add("sentence", c.sentence).add("group", c.group)
                                 .add("help", c.help).add("values", ps).add("endsFlow", c.endsFlow).add("location", c.location)
                                 .add("condition", cond ? std::string(ai::conditionSentence(c.op)) : std::string()).add("plugin", c.plugin));
    }
    Json kinds = jarr();
    for (const ai::KindInfo& k : ai::kinds()) {
        if (k.kind == ai::Node::Kind::Command) continue;
        Json lists = jarr();
        for (const char* l : k.lists) lists.items.push_back(jstr(l));
        Json ps = jarr();
        ai::Node n = ai::makeNode(k.kind);
        for (const ai::ParamInfo& p : ai::nodeParams(n)) ps.items.push_back(Obj().add("name", p.name).add("kind", kind(p.type)));
        kinds.items.push_back(Obj().add("key", k.key).add("title", k.title).add("sentence", k.sentence).add("help", k.help).add("lists", lists).add("values", ps));
    }
    return Obj().add("commands", cmds).add("blocks", kinds);
}

// One command with its arguments in s.args: the JSON object it writes (throws CliError on an error).
static Json cmdFeedback(Session& s);

static Json execute(Session& s) {
    const std::string& c = s.args.command;
    s.timer.on = s.args.has("timing");
    if (c == "ops") return Obj().add("ops", parseJson(kOps, "the operation list"));
    if (c == "trigger-types") return triggerTypesJson();
    if (c == "trigger-blocks") return triggerBlocksJson();
    if (c == "ai-blocks") return cmdAiBlocks();
    if (c == "ai-templates") {
        if (!s.dataOpen) openGameData(s.data, s.args.get("install")), s.dataOpen = true;
        return cmdAiTemplates(s.data);
    }
    if (c == "project-new") return cmdProjectNew(s);
    if (c == "project") {
        if (s.args.positional.empty()) fail("project needs a project (stardraft-cli help)");
        return cmdProject(s);
    }
    if (c == "project-apply") return cmdProjectApply(s);
    if (c == "project-build") return cmdProjectBuild(s);
    if (c == "check") return cmdCheck(s);
    if (c == "pathing-repair") {
        const auto& words = s.args.positional;
        if (words.size() != 3) fail("pathing-repair needs a map, an empty staging folder, and an options JSON file");
        if (!s.dataOpen) {
            openGameData(s.data, s.args.get("install"));
            s.dataOpen = true;
        }
        return runPathingRepair(s.data, upath(words[0]), upath(words[1]),
                                parseJson(readText(upath(words[2])), "repair options"));
    }
    if (c == "feedback") return cmdFeedback(s);
    if (c == "project-triggers") return cmdProjectTriggers(s);
    if (c == "project-triggers-apply") return cmdProjectTriggersApply(s);
    if (c == "project-data") return cmdProjectData(s);
    if (c == "project-data-apply") return cmdProjectDataApply(s);
    if (c == "campaign-new") return cmdCampaignNew(s.args);
    if (c == "campaign") return cmdCampaign(s.args);
    if (c == "campaign-apply")
        return cmdCampaignApply(s.args, [&]() -> const GameData& {
            if (!s.dataOpen) openGameData(s.data, s.args.get("install")), s.dataOpen = true;
            return s.data;
        });
    if (c == "campaign-build") return cmdCampaignBuild(s);
    if (s.args.positional.empty()) fail(c + " needs a map (stardraft-cli help)");
    if (c == "open") return cmdOpen(s);
    if (c == "status") return cmdStatus(s);
    if (c == "new") return cmdNew(s);
    if (c == "add-file") return cmdAddFile(s);
    if (c == "import") return cmdImport(s);
    if (c == "get") return cmdGet(s);
    if (c == "dynamic-compile") return cmdDynamicCompile(s);
    if (c == "dynamic-text") return cmdDynamicText(s);
    if (c == "apply") return cmdApply(s);
    if (c == "undo") return cmdUndoRedo(s, true);
    if (c == "redo") return cmdUndoRedo(s, false);
    if (c == "save") return cmdSave(s);
    if (c == "close") return cmdClose(s);
    if (c == "render") return cmdRender(s);
#ifdef STARDRAFT_SIMULATION
    if (c == "simulate-mining") return cmdSimulateMining(s);
    if (c == "simulate-combat") return cmdSimulateCombat(s);
#endif
    fail("unknown command \"" + c + "\" (stardraft-cli help)");
}

// The answer of a command: {"ok": true, ...} with the fields of its result.
static Json answer(const Json& result) {
    Obj out;
    out.add("ok", true);
    for (auto& f : result.fields) out.add(f.first, f.second);
    return out;
}
static Json failure(const std::string& error) { return Obj().add("ok", false).add("error", error); }

// The user folder (UTF-8: also a name that is not ASCII), or empty.
static std::string userFolder() {
#ifdef _WIN32
    const wchar_t* w = _wgetenv(L"USERPROFILE");
    return w ? ustr(fs::path(w)) : std::string();
#else
    const char* h = std::getenv("HOME");
    return h ? std::string(h) : std::string();
#endif
}

// The text with the user folder as ~, in each way that a path to it is written: C:\Users\name, C:/Users/name, Git
// Bash's /c/Users/name, WSL's /mnt/c/Users/name; the letters in any case (Windows paths are not case-sensitive).
static std::string withoutUserFolder(std::string text) {
    const std::string home = userFolder();
    if (home.size() <= 3) return text;
    std::vector<std::string> forms;
    std::string slash = home;
    std::replace(slash.begin(), slash.end(), '\\', '/');
    if (slash.size() > 2 && slash[1] == ':') {  // a drive: C:/Users/name
        const std::string drive(1, char(std::tolower(static_cast<unsigned char>(slash[0]))));
        forms.push_back("/mnt/" + drive + slash.substr(2));
        forms.push_back("/" + drive + slash.substr(2));
    }
    forms.push_back(home);
    forms.push_back(slash);
    auto lowerAscii = [](std::string v) {
        for (char& c : v)
            if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        return v;
    };
    for (const std::string& f : forms) {
        const std::string want = lowerAscii(f);
        for (size_t at; (at = lowerAscii(text).find(want)) != std::string::npos;) text.replace(at, f.size(), "~");
    }
    return text;
}

// The editor's plugins, as its settings file has them (every report says them, as the editor's): Cosmonarchy BW loaded
// or not (the setting GameMode; before it, CosmonarchyMode), with its install folder's name (not the whole path: it may
// hold the user's name). The file: STARDRAFT_SETTINGS, else the editor's own place (apps/editor/shell_sdl.inc).
static std::string feedbackPluginsLine() {
    fs::path file;
    if (const char* e = std::getenv("STARDRAFT_SETTINGS"); e && *e) file = fs::u8path(e);
#ifdef _WIN32
    else if (const char* a = std::getenv("APPDATA"); a && *a) file = fs::u8path(a) / "StarDraft" / "settings.json";
#elif defined(__APPLE__)
    else if (const char* h = std::getenv("HOME"); h && *h) file = fs::u8path(h) / "Library" / "Application Support" / "StarDraft" / "settings.json";
#else
    else if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) file = fs::u8path(x) / "StarDraft" / "settings.json";
    else if (const char* h = std::getenv("HOME"); h && *h) file = fs::u8path(h) / ".config" / "StarDraft" / "settings.json";
#endif
    // (the editor's line: core/cmbw.inc reportPluginsLine; the folder the user chose, else the one found)
    const std::string chosen = file.empty() ? std::string() : stardraft::Settings(file).text("CosmonarchyFolder").value_or("");
    fs::path folder = !chosen.empty() ? stardraft::cmbw::installIn(fs::u8path(chosen)) : fs::path();
    if (folder.empty()) folder = stardraft::cmbw::findInstall();
    if (folder.empty()) return "Mods: Cosmonarchy BW not installed";
    return "Mods: Cosmonarchy BW (CMBW) installed, its folder " + std::string(reinterpret_cast<const char*>(folder.filename().u8string().c_str()));
}

// feedback "<text>" [--file f] [--dry-run]: files the text as a GitHub issue (label "feedback"), as the editor's
// Report feedback does, with the version, the system and the editor's plugins. The user folder shows as ~. --dry-run
// gives the issue's text and sends nothing.
static Json cmdFeedback(Session& s) {
    std::string text;
    if (s.args.has("file")) text = readText(upath(s.args.get("file")));
    for (const std::string& w : s.args.positional) text += (text.empty() ? "" : " ") + w;
    std::erase(text, '\r');
    while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) text.pop_back();
    if (text.empty()) fail("usage: stardraft-cli feedback \"<text>\" (or --file <text file>)");
    text = withoutUserFolder(text);
    std::string summary = text.substr(0, text.find('\n'));
    if (summary.size() > 60) {  // (cut before a whole UTF-8 character: GitHub refuses a broken one)
        size_t n = 57;
        while (n > 0 && (static_cast<unsigned char>(summary[n]) & 0xC0) == 0x80) --n;
        summary = summary.substr(0, n) + "...";
    }
#ifdef _WIN32
    const char* system = "Windows";
#elif defined(__APPLE__)
    const char* system = "macOS";
#else
    const char* system = "Linux";
#endif
    const std::string title = "Feedback on stardraft-cli: " + summary;
    const std::string body = text + "\n\n---\nOn: stardraft-cli\nStarDraft " STARDRAFT_VERSION_NAME ", commit " + stardraft::buildCommit() + "\n" + system + "\n" +
                             feedbackPluginsLine() + "\n";
    if (s.args.has("dry-run")) return Obj().add("sent", false).add("title", title).add("body", body);
    std::string token = STARDRAFT_ISSUES_TOKEN;
    if (token.empty())
        if (const char* e = std::getenv("STARDRAFT_ISSUES_TOKEN")) token = e;
    if (token.empty()) fail("this build cannot send feedback (it has no issues token): report it on GitHub or Discord");
    stardraft::platform::HttpRequest q;
    q.url = "https://api.github.com/repos/stardraft-editor/stardraft/issues", q.method = "POST", q.accept = "application/vnd.github+json";
    q.token = token;
    Json labels = jarr();
    labels.items.push_back(jstr("feedback"));
    q.body = jsonText(Obj().add("title", title).add("body", body).add("labels", labels));
    std::string reply;
    const stardraft::platform::HttpReply r = stardraft::platform::httpRequest(q, &reply);
    if (r.status != 201 || !r.complete) fail("the feedback did not go (HTTP " + std::to_string(r.status) + "); try again later");
    const Json issue = parseJson(reply, "GitHub's answer");
    return Obj().add("sent", true).add("issue", issue.get("number") ? issue.get("number")->n : 0.0).add("url", issue.str("html_url"));
}

// One request of `serve` or of the MCP server: the command and its words as on the command line, and the operations for a
// command that takes them. The game data stays open between the requests.
static Json request(Session& s, const std::vector<std::string>& argv, const Json* ops) {
    Json out;
    try {
        s.args = Args{};
        s.serving = true;
        parseCommandLine(argv, s.args);
        if (s.args.command == "serve" || s.args.command == "mcp" || s.args.command == "help") fail("\"" + s.args.command + "\" is not a request");
        if (s.args.has("install") && s.installKnown && s.args.get("install") != s.installWord)
            fail("the game data is open from another --install: start `serve` again for it");
        if (ops) {
            if (s.args.positional.size() != 1) fail("\"ops\" needs argv with the command and the map only");
            s.args.positional.push_back(jsonText(*ops));
        }
        out = answer(execute(s));
    } catch (const std::exception& e) {
        out = failure(e.what());
    }
    // The game data is open from this request's --install, also when the request then failed.
    if (s.dataOpen && !s.installKnown) s.installKnown = true, s.installWord = s.args.get("install");
    return out;
}

namespace {
#include "mcp_files.inc"
#include "mcp.inc"
}  // namespace

// serve: one JSON request per line on stdin, one JSON answer per line on stdout (docs/dev/CLI.md). A request is
// {"argv": ["apply", "<map>"], "ops": <the operations, for apply>}: the command and its words as on the command line.
// The game data stays open between the requests.
static int serve(Session& s) {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
        Json out;
        try {
            const Json req = parseJson(line, "the request");
            const Json* words = req.get("argv");
            if (!words || words->type != Json::Type::Array || words->items.empty()) fail("a request needs \"argv\": [command, ...]");
            std::vector<std::string> argv{"stardraft-cli"};
            for (const Json& w : words->items) {
                if (w.type != Json::Type::String) fail("every word of \"argv\" must be a string (write numbers as text)");
                argv.push_back(w.s);
            }
            out = request(s, argv, req.get("ops"));
        } catch (const std::exception& e) {
            out = failure(e.what());
        }
        std::printf("%s\n", jsonText(out).c_str());
        std::fflush(stdout);
    }
    return 0;
}

static int run(std::vector<std::string> argv) {
    Editor::mapHistoryOn = kDevFeatures;
    Session s;
    try {
        parseCommandLine(argv, s.args);
    } catch (const std::exception& e) {
        std::printf("%s\n", jsonText(failure(e.what())).c_str());
        return 2;
    }
    const std::string& c = s.args.command;
    if (c.empty() || c == "help" || s.args.has("help")) {
        std::fputs(kUsage, stdout);
        return c.empty() ? 2 : 0;
    }
    if (c == "skill") {  // the skill for agents (apps/cli/SKILL.md), as it is: `stardraft-cli skill > SKILL.md`
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);  // (its lines as they are: Windows adds no CR)
#endif
        std::fwrite(kCliSkill, 1, sizeof kCliSkill, stdout);
        return 0;
    }
    if (c == "serve") return serve(s);
    if (c == "mcp") return runMcp(s);
    try {
        std::printf("%s\n", jsonText(answer(execute(s))).c_str());
        return 0;
    } catch (const std::exception& e) {
        std::printf("%s\n", jsonText(failure(e.what())).c_str());
        return 1;
    }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(size_t(std::max(n, 1)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, s.data(), n, nullptr, nullptr);
        s.resize(std::strlen(s.c_str()));
        args.push_back(s);
    }
    SetConsoleOutputCP(CP_UTF8);
    return run(args);
}
#else
int main(int argc, char** argv) { return run(std::vector<std::string>(argv, argv + argc)); }
#endif
