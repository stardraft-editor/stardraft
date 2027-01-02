#include "stardraft/eud_project.h"
#include "stardraft/triggers.h"

#include "stardraft/dat_edit.h"
#include "stardraft/drawing.h"
#include "stardraft/layers.h"
#include "stardraft/map_file.h"
#include "stardraft/map_history.h"
#include "stardraft/map_notes.h"
#include "stardraft/units.h"
#include "file_write.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace stardraft {

namespace {

// euddraft's .eds syntax: "[section]" headers, "key : value" (or "key = value") lines; ':' '=' and '\'
// inside a key are escaped with '\'.

// Splits "key : value" at the first unescaped ':' or '='; the key comes back unescaped.
bool splitLine(const std::string& line, std::string& key, std::string& value) {
    key.clear();
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) {
            key += line[++i];
            continue;
        }
        if (line[i] == ':' || line[i] == '=') {
            value = line.substr(i + 1);
            auto trim = [](std::string& s) {
                s.erase(0, s.find_first_not_of(" \t"));
                s.erase(s.find_last_not_of(" \t\r") + 1);
            };
            trim(key), trim(value);
            return true;
        }
        key += line[i];
    }
    return false;
}

std::string generic(const fs::path& p) { return p.generic_string(); }

}  // namespace

bool EudProject::create(const fs::path& parent, const std::string& name, const fs::path& map, EudProject& out, std::string& error) {
    std::error_code ec;
    if (name.empty() || name.find_first_of("\\/:*?\"<>|") != std::string::npos) {
        error = "the name cannot be empty or hold \\ / : * ? \" < > |";
        return false;
    }
    const fs::path dir = parent / name;
    if (fs::exists(dir, ec) && !fs::is_empty(dir, ec)) {
        error = dir.string() + " already exists and is not empty";
        return false;
    }
    fs::create_directories(dir / "scripts", ec);
    if (ec) {
        error = "could not create " + dir.string() + ": " + ec.message();
        return false;
    }
    const fs::path mapRel = name + ".scx";
    if (!map.empty() && !fs::copy_file(map, dir / mapRel, fs::copy_options::overwrite_existing, ec)) {
        error = "could not copy the map: " + ec.message();
        return false;
    }
    if (!writeFile(dir / "scripts" / "main.eps",
                   "// " + name + ": your code. euddraft builds this file into the map.\n"
                   "// onPluginStart runs once when the map starts; beforeTriggerExec and afterTriggerExec run every\n"
                   "// trigger cycle.\n\n"
                   "function onPluginStart() {\n}\n\n"
                   "function beforeTriggerExec() {\n}\n\n"
                   "function afterTriggerExec() {\n}\n",
                   error))
        return false;
    out = {};
    out.file_ = dir / kFileName;
    out.name_ = name;
    out.sections_.push_back({"main", {"input: " + generic(mapRel), "output: " + name + "_EUD.scx"}});
    out.sections_.push_back({"eudTurbo", {}});  // EUD Turbo: on by default
    out.sections_.push_back({"scripts/main.eps", {}});
    return out.save(error);
}

bool EudProject::open(const fs::path& fileOrFolder, std::string& error) {
    std::error_code ec;
    const fs::path folder = fs::is_directory(fileOrFolder, ec) ? fileOrFolder : fileOrFolder.parent_path();
    if (fs::exists(folder / kFileName, ec)) return read(folder / kFileName, false, error);
    // No project.stardraft: a .eds (the one given, else the first in the folder) becomes the project.
    fs::path eds = fileOrFolder.extension() == ".eds" ? fileOrFolder : fs::path();
    for (const auto& e : fs::directory_iterator(folder, ec))
        if (eds.empty() && e.path().extension() == ".eds") eds = e.path();
    if (eds.empty()) {
        error = "no " + std::string(kFileName) + " or .eds file in " + folder.string();
        return false;
    }
    if (!read(eds, true, error)) return false;
    file_ = folder / kFileName;
    return save(error);
}

bool EudProject::read(const fs::path& file, bool eds, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        error = "cannot read " + file.string();
        return false;
    }
    std::vector<Section> sections;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string t = line;
        t.erase(0, t.find_first_not_of(" \t"));
        if (t.size() >= 2 && t.front() == '[' && t.back() == ']') {
            sections.push_back({t.substr(1, t.size() - 2), {}});
            continue;
        }
        if (t.empty() || (sections.empty() && t.front() == '#')) continue;  // a comment before the first section
        if (sections.empty()) {
            error = "a setting before any [section] in " + file.string();
            return false;
        }
        sections.back().lines.push_back(line);
    }
    // project.stardraft's [project] is the .eds's [main], with name (not in the .eds) and map (input there).
    std::string name = file.stem().string();
    if (!eds && !sections.empty() && sections.front().name == "project") {
        sections.front().name = "main";
        std::vector<std::string> lines;
        for (const auto& l : sections.front().lines) {
            std::string k, v;
            if (splitLine(l, k, v) && k == "name") name = v;
            else if (splitLine(l, k, v) && k == "format" && std::atoi(v.c_str()) > kFormat) return error = file.string() + " is from a newer version", false;
            else if (splitLine(l, k, v) && k == "map") lines.push_back("input: " + v);
            else lines.push_back(l);
        }
        sections.front().lines = std::move(lines);
    }
    if (sections.empty() || sections.front().name != "main") {
        error = file.string() + (eds ? " has no [main] section" : " has no [project] section");
        return false;
    }
    if (!eds && name == "project") name = file.parent_path().filename().string();
    file_ = file;
    name_ = name;
    sections_ = std::move(sections);
    return true;
}

// The file's text: project.stardraft, or (eds) euddraft's .eds. UTF-8 without BOM, CRLF (as euddraft's own examples
// and EUD Editor write it).
// A [freeze] line that turns euddraft's freeze off ("freeze : 0": any value does).
static bool isFreezeLine(const std::string& line) {
    std::string k, v;
    return splitLine(line, k, v) && k == "freeze";
}

std::string EudProject::text(bool eds) const {
    std::ostringstream o;
    if (!eds) o << "# StarDraft project. Build writes " << name_ << ".eds for euddraft from this file.\r\n\r\n";
    for (size_t i = 0; i < sections_.size(); ++i) {
        // The remake code makes units that only the build map leaves out: with the project's map (a build that did not
        // write the build map, such as euddraft_tool's), the units would be there twice.
        if (eds && !useBuildMap_ && sections_[i].name == "generated/remake.eps") continue;
        // The triggers give the units more sprites after the elements' pixels are made. From the map's start, the plugin would stop the map.
        if (eds && sections_[i].name == "unlimiter" && std::any_of(sections_.begin(), sections_.end(), [](const Section& s) { return s.name == "generated/sdmore.py"; })) continue;
        if (i) o << "\r\n";
        if (i == 0 && !eds) {
            o << "[project]\r\nname: " << name_ << "\r\n";
            for (const auto& l : sections_[0].lines) {
                std::string k, v;
                o << (splitLine(l, k, v) && k == "input" ? "map: " + v : l) << "\r\n";
            }
            continue;
        }
        o << '[' << sections_[i].name << "]\r\n";
        // Freeze where it does not work (freezeWorks): off in the .eds, whatever the project says.
        const bool freezeOff = eds && !freezeWorks() && sections_[i].name == "freeze";
        if (freezeOff) o << "freeze : 0\r\n";
        for (const auto& l : sections_[i].lines) {
            if (freezeOff && isFreezeLine(l)) continue;
            std::string k, v;
            // The map that Build made for euddraft (writeBuildMap): the .eds's input.
            if (eds && i == 0 && useBuildMap_ && splitLine(l, k, v) && k == "input") {
                o << "input: " << generic(buildMap().lexically_relative(folder())) << "\r\n";
                continue;
            }
            if (eds && i == 0 && splitLine(l, k, v) && (k == "debug" || k == "trace" || k == "remake" || k == "drawerrors" || k == "doodadpins" || k == "protectedterrain")) continue;  // StarDraft's own settings: not for euddraft (the last two: an older project's; the map's data has them now)
            o << l << "\r\n";
        }
        // A trace build: euddraft's debug mode (any "debug" key turns it on, so it is written only when on).
        if (eds && i == 0 && traceBuild()) o << "debug: 1\r\n";
    }
    if (eds && !freezeWorks() && !plugin("freeze")) o << "\r\n[freeze]\r\nfreeze : 0\r\n";
    return o.str();
}

bool EudProject::save(std::string& error) const { return writeFile(file_, text(false), error); }

bool EudProject::writeEds(std::string& error) const { return writeFile(edsFile(), text(true), error); }

std::string EudProject::mainValue(const std::string& key) const {
    std::string k, v;
    for (const auto& l : sections_.front().lines)
        if (splitLine(l, k, v) && k == key) return v;
    return {};
}

fs::path EudProject::inputMap() const {
    const fs::path p = mainValue("input");
    return p.is_absolute() ? p : folder() / p;
}

fs::path EudProject::outputMap() const {
    const fs::path p = mainValue("output");
    return p.is_absolute() ? p : folder() / p;
}

void EudProject::setOutputMap(const fs::path& file) { setMapLine("output", file); }

void EudProject::setInputMap(const fs::path& file) { setMapLine("input", file); }

void EudProject::setMapLine(const std::string& key, const fs::path& file) {
    std::error_code ec;
    fs::path rel = fs::relative(file, folder(), ec);
    const bool inside = !ec && !rel.empty() && rel.native().rfind(fs::path("..").native(), 0) != 0;
    const std::string value = inside ? generic(rel) : fs::path(file).make_preferred().string();
    auto& lines = sections_.front().lines;
    std::string k, v;
    for (auto& l : lines)
        if (splitLine(l, k, v) && k == key) {
            l = key + ": " + value;
            return;
        }
    lines.push_back(key + ": " + value);
}

std::vector<EudProject::SyncCopy> EudProject::syncCopies(const std::vector<std::string>& computers) const {
    const auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return s;
    };
    const auto utf8 = [](const fs::path& p) {
        const std::u8string s = p.u8string();
        return std::string(s.begin(), s.end());
    };
    // What follows the file's name in a copy's name: "-<computer>", or "-<computer>-<number>".
    const auto ofComputer = [&](const std::string& rest) {
        for (const std::string& c : computers) {
            const std::string mark = "-" + lower(c);
            if (c.empty() || rest.rfind(mark, 0) != 0) continue;
            const std::string more = rest.substr(mark.size());
            if (more.empty() || (more.size() > 1 && more[0] == '-' && more.find_first_not_of("0123456789", 1) == std::string::npos)) return true;
        }
        return false;
    };
    std::vector<fs::path> own = {file_, inputMap()};
    for (const char* name : {"triggers.json", "media.json", "aiscripts.json"}) own.push_back(folder() / name);
    for (const char* name : {"strings.json", "requirements.json", "buttons.json", "unit_display.json"}) own.push_back(folder() / "dat" / name);
    for (const DatSchema& s : DatSchema::all()) own.push_back(datFile(s.name));
    for (const std::string& s : scripts())
        if (!isGenerated(s) && !isLinked(s)) own.push_back(scriptFile(s));
    std::map<fs::path, std::vector<fs::path>> folders;  // (each folder is read once)
    for (const fs::path& f : own) folders[f.parent_path()].push_back(f);
    std::vector<SyncCopy> out;
    for (const auto& [dir, files] : folders) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const fs::path& p = it->path();
            const std::string stem = lower(utf8(p.stem())), ext = lower(utf8(p.extension()));
            const auto of = std::find_if(files.begin(), files.end(), [&](const fs::path& f) {
                const std::string base = lower(utf8(f.stem()));
                return ext == lower(utf8(f.extension())) && stem.rfind(base, 0) == 0 && ofComputer(stem.substr(base.size()));
            });
            // (a file of the project can have such a name itself: a map that the user chose)
            if (of != files.end() && std::none_of(files.begin(), files.end(), [&](const fs::path& f) { return f.filename() == p.filename(); })) out.push_back({*of, p});
        }
    }
    std::sort(out.begin(), out.end(), [](const SyncCopy& a, const SyncCopy& b) { return a.copy < b.copy; });
    return out;
}

fs::path EudProject::backupPath(const fs::path& version, const fs::path& file) {
    std::error_code ec;
    const auto written = fs::last_write_time(version, ec);
    // (the file's clock as the system clock, by the offset between the two now)
    auto sys = std::chrono::system_clock::now();
    if (!ec) sys += std::chrono::duration_cast<std::chrono::system_clock::duration>(written - fs::file_time_type::clock::now());
    const std::time_t t = std::chrono::system_clock::to_time_t(sys);
    char when[32] = "";
    if (const std::tm* tm = std::localtime(&t)) std::strftime(when, sizeof when, " %Y-%m-%d %H%M", tm);
    for (int n = 1;; ++n) {
        fs::path name = file.stem();
        name += std::string(" (backup") + when + (n > 1 ? " " + std::to_string(n) : "") + ")";
        name += file.extension();
        if (fs::path p = file.parent_path() / name; !fs::exists(p, ec)) return p;
    }
}

std::vector<std::string> EudProject::scripts() const {
    std::vector<std::string> out;
    for (const auto& s : sections_) {
        const std::string ext = fs::path(s.name).extension().string();
        if (ext == ".eps" || ext == ".py") out.push_back(s.name);
    }
    return out;
}

bool EudProject::ownScripts() const {
    const auto all = scripts();
    return std::any_of(all.begin(), all.end(), [](const std::string& s) { return !isGenerated(s); });
}

void EudProject::addScript(const std::string& relativePath) {
    for (const auto& s : sections_)
        if (s.name == relativePath) return;
    sections_.push_back({relativePath, {}});
}

fs::path EudProject::scriptFile(const std::string& section) const {
    const fs::path p = section;
    return p.is_absolute() ? p : (folder() / p).lexically_normal();
}

std::string EudProject::linkScript(const fs::path& file) {
    std::error_code ec;
    const fs::path full = fs::absolute(file, ec).lexically_normal();
    // Relative when the file is on the folder's drive ("../shared/main.eps"); else the full path.
    const fs::path rel = full.root_name() == folder().root_name() ? full.lexically_relative(folder()) : fs::path();
    const std::string name = !rel.empty() ? rel.generic_string() : fs::path(full).make_preferred().string();
    addScript(name);
    return name;
}

bool EudProject::isLinked(const std::string& section) {
    const fs::path p = section;
    return p.is_absolute() || section.rfind("../", 0) == 0 || section.rfind("..\\", 0) == 0;
}

std::vector<std::string> EudProject::missingScripts() const {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& s : scripts())
        if (!isGenerated(s) && !fs::is_regular_file(scriptFile(s), ec)) out.push_back(s);  // generated code: Build writes it
    return out;
}

std::string EudProject::missingScriptText(const std::string& section) const {
    return std::string("Build stopped: ") + (isLinked(section) ? "the linked file " : "the script ") + section + " is not found (" +
           fs::path(scriptFile(section)).make_preferred().string() + "). Put the file back, or remove it from the build on the Project page.";
}

bool EudProject::scriptError(const std::string& log, ScriptError& out) const {
    // Each "[epScript] Compiling "<path>"..." line: the module's file (the path is relative to the .eds's folder).
    // euddraft writes the errors (stderr) before the "Compiling" lines (stdout) in the log: read those first. A "Compiled
    // failed for <full path>" line names a file too.
    out = {};
    std::vector<fs::path> compiled;
    {
        std::istringstream in(log);
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            static const std::string kCompiling = "[epScript] Compiling \"", kFailed = "Compiled failed for ";
            if (const size_t c = line.find(kCompiling); c != std::string::npos) {
                const size_t start = c + kCompiling.size(), end = line.find('"', start);
                if (end != std::string::npos) {
                    const fs::path p = line.substr(start, end - start);
                    compiled.push_back(p.is_absolute() ? p.lexically_normal() : (folder() / p).lexically_normal());
                }
            } else if (const size_t f = line.find(kFailed); f != std::string::npos) {
                const fs::path p = line.substr(f + kFailed.size());
                if (p.is_absolute()) compiled.push_back(p.lexically_normal());
            }
        }
    }
    std::istringstream in(log);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        static const std::string kModule = "Module \"";
        const size_t m = line.find(kModule);
        if (m == std::string::npos || line.find("[Error", 0) == std::string::npos) continue;
        const size_t nameEnd = line.find('"', m + kModule.size());
        if (nameEnd == std::string::npos || line.compare(nameEnd, 7, "\" Line ") != 0) continue;
        const std::string module = line.substr(m + kModule.size(), nameEnd - m - kModule.size());
        const int at = std::atoi(line.c_str() + nameEnd + 7);
        const size_t colon = line.find(" : ", nameEnd);
        const std::string message = colon == std::string::npos ? std::string() : line.substr(colon + 3);
        if (out.line > 0) {
            // A second line for the same place often says more ("Incomplete statement..." after "General syntax error").
            if (module == out.module && at == out.line && out.message == "General syntax error" && !message.empty()) out.message = message;
            continue;
        }
        out = {};
        out.module = module, out.line = at, out.message = message;
        // The module's file: the last file compiled with its name (a dotted module: its last part), else a script.
        const std::string stem = out.module.substr(out.module.rfind('.') == std::string::npos ? 0 : out.module.rfind('.') + 1);
        for (auto it = compiled.rbegin(); it != compiled.rend() && out.file.empty(); ++it)
            if (it->stem().string() == stem) out.file = *it;
        for (const auto& s : scripts())
            if (out.file.empty() && fs::path(s).stem().string() == stem) out.file = scriptFile(s);
    }
    return out.line > 0;
}

bool EudProject::writeGenerated(const std::vector<const DatTable*>& tables, std::string& error) {
    std::error_code ec;
    bool changedEds = false;
    std::string writeError;
    for (const DatTable* t : tables) {
        const std::string section = "generated/" + t->schema().name + ".eps";
        const fs::path file = folder() / section;
        auto it = std::find_if(sections_.begin(), sections_.end(), [&](const Section& s) { return s.name == section; });
        if (t->writtenCount() == 0) {
            fs::remove(file, ec);
            if (it != sections_.end()) sections_.erase(it), changedEds = true;
            continue;
        }
        fs::create_directories(file.parent_path(), ec);
        if (!writeFile(file, t->editsScript(), writeError)) break;  // the sections changed until now are still saved
        if (it == sections_.end()) {
            // Right after [main]: before the scripts, so they run with the edited values in place.
            sections_.insert(sections_.begin() + 1, {section, {}});
            changedEds = true;
        }
    }
    if (changedEds && !save(error)) return false;
    return writeError.empty() || (error = writeError, false);
}

bool EudProject::writeGeneratedScript(const std::string& name, const std::string& code, std::string& error) {
    std::error_code ec;
    const std::string section = "generated/" + name;
    const fs::path file = folder() / section;
    auto it = std::find_if(sections_.begin(), sections_.end(), [&](const Section& s) { return s.name == section; });
    bool changedEds = false;
    if (code.empty()) {
        fs::remove(file, ec);
        if (it != sections_.end()) sections_.erase(it), changedEds = true;
    } else {
        fs::create_directories(file.parent_path(), ec);
        if (!writeFile(file, code, error)) return false;
        // The triggers import their helpers from a file of their own next to them (not a plugin: no .eds section).
        if (name == "triggers.eps" && !writeFile(file.parent_path() / "sdlib.eps", TriggerSet::helperLibrary(), error)) return false;
        if (it == sections_.end()) {
            // After [main] and the generated .dat code, before the scripts. The preplaced units are made again before
            // the triggers run, so that the triggers see the new units.
            auto at = sections_.begin() + 1;
            while (at != sections_.end() && isGenerated(at->name) && !(name == "remake.eps" && at->name == "generated/triggers.eps")) ++at;
            sections_.insert(at, {section, {}});
            changedEds = true;
        }
    }
    // The scripts run in the order of the .eds: the data edits, then the units and the player colors, then the triggers (a trigger that runs on
    // map start changes the edited buttons and texts, not the game's). A file with another order is put right.
    static const char* const kOrder[] = {"sdmore.py", "strings.eps", "requirements.eps", "buttons.eps", "unit_display.eps", "remake.eps", "player_colors.py", "triggers.eps"};
    const auto rank = [](const Section& s) {
        for (int i = 0; i < 8; ++i)
            if (s.name == std::string("generated/") + kOrder[i]) return std::max(0, i - 4);
        return -1;
    };
    std::vector<size_t> places;
    std::vector<Section> scripts;
    for (size_t i = 0; i < sections_.size(); ++i)
        if (rank(sections_[i]) >= 0) places.push_back(i), scripts.push_back(sections_[i]);
    const auto before = [&](const Section& a, const Section& b) { return rank(a) < rank(b); };
    if (!std::is_sorted(scripts.begin(), scripts.end(), before)) {
        std::stable_sort(scripts.begin(), scripts.end(), before);
        for (size_t i = 0; i < places.size(); ++i) sections_[places[i]] = scripts[i];
        changedEds = true;
    }
    return !changedEds || save(error);
}

bool EudProject::turbo() const {
    return std::any_of(sections_.begin(), sections_.end(), [](const Section& s) { return s.name == "eudTurbo"; });
}
bool EudProject::unlimiter() const {
    return std::any_of(sections_.begin(), sections_.end(), [](const Section& s) { return s.name == "unlimiter"; });
}
bool EudProject::freeze() const {
    const std::vector<std::string> lines = sectionLines("freeze");
    return std::none_of(lines.begin(), lines.end(), isFreezeLine);
}
void EudProject::setFreeze(bool on) {
    std::vector<std::string> lines = sectionLines("freeze");  // (its other lines, such as "prompt", stay)
    lines.erase(std::remove_if(lines.begin(), lines.end(), isFreezeLine), lines.end());
    if (!on) lines.push_back("freeze : 0");
    setSectionLines("freeze", std::move(lines));
}
bool EudProject::freezeWorks() {
#ifdef __APPLE__
    return false;
#else
    return true;
#endif
}
bool EudProject::debugBuild() const { return mainValue("debug") == "1"; }
void EudProject::setDebugBuild(bool on) {
    if (on == debugBuild() || sections_.empty()) return;
    auto& lines = sections_.front().lines;
    std::string k, v;
    lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const std::string& l) { return splitLine(l, k, v) && k == "debug"; }), lines.end());
    if (on) lines.push_back("debug: 1");
}

bool EudProject::traceBuild() const { return mainValue("trace") == "1"; }
void EudProject::setTraceBuild(bool on) {
    if (on == traceBuild() || sections_.empty()) return;
    auto& lines = sections_.front().lines;
    std::string k, v;
    lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const std::string& l) { return splitLine(l, k, v) && k == "trace"; }), lines.end());
    if (on) lines.push_back("trace: 1");
}

void EudProject::setMainValue(const std::string& key, const std::string& value) {
    if (sections_.empty() || value == mainValue(key)) return;
    auto& lines = sections_.front().lines;
    std::string k, v;
    lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const std::string& l) { return splitLine(l, k, v) && k == key; }), lines.end());
    if (!value.empty()) lines.push_back(key + ": " + value);
}
bool EudProject::drawErrors() const { return mainValue("drawerrors") == "1"; }
void EudProject::setDrawErrors(bool on) { setMainValue("drawerrors", on ? "1" : ""); }

void EudProject::addMainLines(const std::vector<std::string>& add, std::vector<std::string>& skipped) {
    if (sections_.empty()) return;
    auto& lines = sections_.front().lines;
    for (const std::string& l : add) {
        std::string k, v;
        if (l.find_first_not_of(" \t") == std::string::npos) continue;
        const bool own = splitLine(l, k, v) && (k == "input" || k == "output" || k == "name" || k == "map" || k == "debug" || k == "trace" ||
                                                k == "remake" || k == "drawerrors" || k == "doodadpins" || k == "protectedterrain" || !mainValue(k).empty());
        if (own) skipped.push_back(l);
        else lines.push_back(l);
    }
}

bool EudProject::remakeUnits() const { return mainValue("remake") == "1"; }
void EudProject::setRemakeUnits(bool on) {
    if (on == remakeUnits() || sections_.empty()) return;
    auto& lines = sections_.front().lines;
    std::string k, v;
    lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const std::string& l) { return splitLine(l, k, v) && k == "remake"; }), lines.end());
    if (on) lines.push_back("remake: 1");
}

bool EudProject::remakeKeeps(const Unit& u, bool building) {
    const bool inTransport = (u.state & u.validState & UnitState::InTransit) && !building;
    return inTransport || u.relatedSerial || (u.links & (UnitLink::Nydus | UnitLink::Addon));
}

EudProject::RemakePlan EudProject::planRemake(const std::vector<Unit>& units, const UnitTypes& unitTypes, const std::vector<uint16_t>& types,
                                              int freeProperties, int mapWidth, int mapHeight) {
    RemakePlan plan;
    std::vector<bool> remake(unitTypes.size());
    for (uint16_t t : types)
        if (t < remake.size()) remake[t] = true;
    // The other unit of a link (an add-on's building, a Nydus Canal's exit) stays too: the link names its serial.
    std::set<uint32_t> linkedSerials;
    for (const Unit& u : units)
        if (u.relatedSerial) linkedSerials.insert(u.relatedSerial);
    std::map<std::string, int> properties;  // a property's arguments, and its set number (1, 2, ...)
    std::vector<const std::string*> sets;   // the sets' arguments, by number - 1
    std::ostringstream table;
    for (size_t i = 0; i < units.size(); ++i) {
        const Unit& u = units[i];
        if (u.type >= remake.size() || !remake[u.type] || u.owner > 11) continue;
        const UnitType& ut = unitTypes[u.type];
        if (remakeKeeps(u, ut.is(UnitFlag::Building))) {
            ++((u.state & u.validState & UnitState::InTransit) && !ut.is(UnitFlag::Building) ? plan.loaded : plan.linked);
            continue;
        }
        if (linkedSerials.count(u.serial)) {
            ++plan.linked;
            continue;
        }
        if (u.type > 227) {  // a "code unit": CreateUnit cannot make it reliably
            ++plan.codeUnit;
            continue;
        }
        if (mapWidth > 0 && mapHeight > 0) {  // CreateUnit and a preplaced unit differ at the map's edge: it stays
            int left = int(u.x) - ut.sizeLeft, top = int(u.y) - ut.sizeUp, right = int(u.x) + ut.sizeRight + 1, bottom = int(u.y) + ut.sizeDown + 1;
            if (ut.is(UnitFlag::Building)) {
                left = std::min(left, int(u.x) - ut.placementWidth / 2), top = std::min(top, int(u.y) - ut.placementHeight / 2);
                right = std::max(right, int(u.x) - ut.placementWidth / 2 + ut.placementWidth);
                bottom = std::max(bottom, int(u.y) - ut.placementHeight / 2 + ut.placementHeight);
            }
            if (left <= 0 || top <= 0 || right >= mapWidth * 32 || bottom >= mapHeight * 32) {
                ++plan.edge;
                continue;
            }
        }
        // The values that differ from those of a new unit (a property field that is not set: full hit points, shields
        // and energy, no states). A mineral field or a geyser always gets its resources.
        std::string args;
        auto add = [&](const std::string& a) { args += (args.empty() ? "" : ", ") + a; };
        auto percent = [&](uint16_t prop, uint8_t value, const char* name) {
            if ((u.validProps & prop) && value != 100) add(std::string(name) + "=" + std::to_string(std::min<int>(value, 100)));
        };
        percent(UnitProp::HitPoints, u.hitPoints, "hitpoint");
        percent(UnitProp::Shields, u.shields, "shield");
        percent(UnitProp::Energy, u.energy, "energy");
        if ((u.validProps & UnitProp::Resources) && ut.is(UnitFlag::ResourceContainer)) add("resource=" + std::to_string(u.resources));
        if ((u.validProps & UnitProp::Hangar) && u.hangar) add("hanger=" + std::to_string(u.hangar));
        const uint16_t states = u.state & u.validState;
        if (states & UnitState::Cloaked) add("cloaked=True");
        if (states & UnitState::Burrowed) add("burrowed=True");
        if (states & UnitState::InTransit) add("intransit=True");  // a lifted building
        if (states & UnitState::Hallucinated) add("hallucinated=True");
        if (states & UnitState::Invincible) add("invincible=True");
        if (!args.empty() && !properties.count(args)) {
            if (int(properties.size()) >= freeProperties) {
                ++plan.noProperty;
                continue;
            }
            const auto at = properties.emplace(args, int(properties.size()) + 1).first;
            sets.push_back(&at->first);
        }
        plan.made.push_back(i);
        // A record: x | y << 16, then type | player << 8 | property set << 16 (0: no set).
        const unsigned set = args.empty() ? 0u : unsigned(properties[args]);
        char record[64];
        std::snprintf(record, sizeof record, "    0x%08X, 0x%08X,", unsigned(u.x) | unsigned(u.y) << 16, unsigned(u.type) | unsigned(u.owner) << 8 | set << 16);
        std::string name = ut.name;  // (a comment: printable ASCII only)
        for (char& ch : name)
            if ((unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E) ch = '?';
        table << record << "  # UNIT " << i << ": " << name << "\n";
    }
    plan.properties = int(properties.size());
    if (plan.made.empty()) return plan;
    std::ostringstream o;
    o << "// Generated by StarDraft: the game makes the preplaced units before the .dat edits run, so they keep the old\n"
         "// graphics. Build takes each preplaced unit that the edits give other graphics out of the map that euddraft gets,\n"
         "// and this code makes it at the start, in the map's UNIT order, on its place, for its owner and with its values\n"
         "// (Project page, \"New graphics for preplaced units\"). Do not edit: it is rewritten on every build.\n\n"
         "import remake_units;  // the table of the units (remake_units.py: data only)\n\n"
         "function onPluginStart() {\n"
         "    const units = remake_units.units;\n"
         "    // Location 1 goes to each unit's place, then back to its place.\n"
         "    const left = dwread(0x58DC60);\n"
         "    const top = dwread(0x58DC64);\n"
         "    const right = dwread(0x58DC68);\n"
         "    const bottom = dwread(0x58DC6C);\n"
         "    const flags = dwread(0x58DC70);  // its elevation flags (high word): none, so that it has units of each height\n"
         "    SetMemoryX(0x58DC70, SetTo, 0, 0xFFFF0000);\n"
         "    for (var i = 0; i < "
      << plan.made.size()
      << "; i++) {\n"
         "        const place = units[2 * i];\n"
         "        const what = units[2 * i + 1];\n"
         "        const x = place & 0xFFFF;\n"
         "        const y = place >> 16;\n"
         "        const type = what & 0xFF;\n"
         "        const player = (what >> 8) & 0xFF;\n"
         "        const property = what >> 16;\n"
         "        // The game makes no preplaced units for a slot of players 1 to 8 that nobody plays.\n"
         "        if (player < 8 && !playerexist(player)) continue;\n"
         "        setloc(1, x, y, x, y);\n";
    if (sets.empty()) {
        o << "        CreateUnit(1, type, 1, player);\n";
    } else {
        // CreateUnitWithProperties takes its property set when the map is built: one case for each set.
        o << "        switch (property) {\n"
             "        case 0: CreateUnit(1, type, 1, player); break;\n";
        for (size_t k = 0; k < sets.size(); ++k)
            o << "        case " << k + 1 << ": CreateUnitWithProperties(1, type, 1, player, UnitProperty(" << *sets[k] << ")); break;\n";
        o << "        }\n";
    }
    o << "    }\n"
         "    setloc(1, left, top, right, bottom);\n"
         "    SetMemory(0x58DC70, SetTo, flags);\n"
         "}\n";
    plan.code = o.str();
    // The table in a Python module: plain data in the map (in epScript, each value of a list is an object of its own).
    plan.table = "# Generated by StarDraft with remake.eps: the preplaced units that it makes, in the map's UNIT order, two values\n"
                 "# each: x | y << 16, then type | player << 8 | property set << 16 (0: none; n: case n in remake.eps). Do not edit.\n"
                 "from eudplib import EUDArray\n\n"
                 "units = EUDArray([\n" +
                 table.str() + "])\n";
    return plan;
}

bool EudProject::writeRemakeCode(const RemakePlan& plan, std::string& error) {
    std::error_code ec;
    const fs::path table = folder() / "generated" / "remake_units.py";
    // Python's cache of the table goes: it knows a change by the file's time in seconds and its size, and a table with
    // other values has the same size.
    for (auto it = fs::directory_iterator(folder() / "generated" / "__pycache__", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->path().filename().string().rfind("remake_units.", 0) == 0) fs::remove(it->path(), ec);
    ec.clear();
    if (plan.code.empty()) fs::remove(table, ec);
    else if (fs::create_directories(table.parent_path(), ec), !writeFile(table, plan.table, error)) return false;
    return writeGeneratedScript("remake.eps", plan.code, error);
}

bool EudProject::writeBuildMap(const std::vector<size_t>& leaveOut, std::string& error) {
    std::error_code ec;
    useBuildMap_ = false;
    const fs::path out = buildMap(), in = inputMap();
    std::string ext = in.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    const bool archive = ext != ".chk";
    // StarDraft's own files (the history, the layers, the notes, the map's settings) are not for the players.
    std::vector<ArchiveFile> files;
    size_t own = 0;
    if (archive) {
        // (by their names too: another program can leave the archive with no list of its files)
        if (!readMapFiles(in, files, error, {kHistoryFile, kMapNotesFile, kNotesFile, kLayersFile, kLayersBaseFile})) return error = in.string() + ": " + error, false;
        own = std::erase_if(files, [](const ArchiveFile& f) { return f.name.rfind("stardraft\\", 0) == 0; });
    }
    const bool asItIs = leaveOut.empty() && !own;  // (euddraft reads the project's map)
    // A project's map in generated/ would be the build map itself: never removed or written over.
    if (out.lexically_normal() == in.lexically_normal() || fs::equivalent(out, in, ec)) {
        if (asItIs) return true;
        return error = "the project's map " + in.string() + " is in the generated folder. Move it out of that folder, then build again", false;
    }
    if (asItIs) {
        fs::remove(out, ec);
        return true;
    }
    Bytes raw;
    if (archive) {
        const std::string chkName = kChkArchivePath;
        for (const ArchiveFile& f : files)
            if (f.name.size() == chkName.size() && std::equal(f.name.begin(), f.name.end(), chkName.begin(), [](char a, char b) {
                    return std::tolower((unsigned char)a) == std::tolower((unsigned char)b);
                }))
                raw = f.data;
    } else {
        std::ifstream f(in, std::ios::binary);
        raw.assign(std::istreambuf_iterator<char>(f), {});
    }
    if (raw.empty()) return error = in.string() + " has no scenario.chk", false;
    Chk chk = Chk::parse(raw);
    const std::vector<Unit> units = readUnits(chk);
    std::vector<bool> drop(units.size());
    for (size_t i : leaveOut) {
        if (i >= units.size()) return error = in.string() + " has fewer units than the map that Build saved", false;
        drop[i] = true;
    }
    std::vector<Unit> keep;
    for (size_t i = 0; i < units.size(); ++i)
        if (!drop[i]) keep.push_back(units[i]);
    writeUnits(chk, keep);
    fs::create_directories(out.parent_path(), ec);
    const Bytes bytes = chk.serialize();
    if (archive ? !writeMap(out, bytes, files, error)
                : !writeFile(out, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), error))
        return false;
    useBuildMap_ = true;
    return true;
}

bool EudProject::plugin(const std::string& name) const {
    return std::any_of(sections_.begin(), sections_.end(), [&](const Section& s) { return s.name == name; });
}
void EudProject::setPlugin(const std::string& name, bool on, std::vector<std::string> lines) {
    if (!on) return void(removeSection(name));
    if (plugin(name)) return setSectionLines(name, std::move(lines));
    sections_.insert(sections_.begin() + (sections_.empty() ? 0 : 1), {name, std::move(lines)});  // a plugin: right after [main]
}

std::vector<std::string> EudProject::sectionLines(const std::string& name) const {
    for (const auto& s : sections_)
        if (s.name == name) return s.lines;
    return {};
}

void EudProject::setSectionLines(const std::string& name, std::vector<std::string> lines) {
    auto it = std::find_if(sections_.begin() + (sections_.empty() ? 0 : 1), sections_.end(), [&](const Section& s) { return s.name == name; });
    if (lines.empty()) {
        if (it != sections_.end()) sections_.erase(it);
        return;
    }
    if (it != sections_.end()) return void(it->lines = std::move(lines));
    auto at = sections_.begin() + (sections_.empty() ? 0 : 1);
    while (at != sections_.end() && isGenerated(at->name)) ++at;
    sections_.insert(at, {name, std::move(lines)});
}

bool EudProject::removeSection(const std::string& name) {
    auto it = std::find_if(sections_.begin() + 1, sections_.end(), [&](const Section& s) { return s.name == name; });
    if (it == sections_.end()) return false;
    sections_.erase(it);
    return true;
}

bool EudProject::moveScript(const std::string& name, int delta) {
    for (size_t i = 1; i < sections_.size(); ++i) {
        if (sections_[i].name != name || isGenerated(name)) continue;
        const size_t j = size_t(int(i) + delta);
        if (j < 1 || j >= sections_.size() || isGenerated(sections_[j].name)) return false;
        std::swap(sections_[i], sections_[j]);
        return true;
    }
    return false;
}

euddraft::BuildResult EudProject::compile(const fs::path& chosen, const std::function<void(const std::string&)>& onLine) const {
    euddraft::BuildResult r;
    // A missing script (a linked file moved or deleted): stop before euddraft, with the file's name.
    if (const auto missing = missingScripts(); !missing.empty()) {
        for (const auto& s : missing) r.errors.push_back(missingScriptText(s));
        r.log = r.errors.front() + "\n";
        if (onLine) onLine(r.errors.front());
        return r;
    }
    auto use = euddraft::find(chosen);
    if (!use) {
        // StarDraft keeps its own copy: fetch the newest on the first build.
        if (onLine) onLine("No euddraft yet: fetching the newest release...");
        euddraft::Release rel;
        EuddraftInstall in;
        std::string err;
        if (!euddraft::latestRelease(rel, err) || !euddraft::install(rel, in, err, onLine)) {
            r.log = "Could not get euddraft: " + err;
            r.errors.push_back(r.log);
            if (onLine) onLine(r.log);
            return r;
        }
        use = in;
    }
    std::error_code ec;
    fs::create_directories(outputMap().parent_path(), ec);
    if (!traceBuild()) fs::remove(traceMap(), ec);  // the new map has no trace code: an old trace file does not fit it
    std::string err;
    if (!writeEds(err)) {
        r.log = err;
        r.errors.push_back(err);
        if (onLine) onLine(err);
        return r;
    }
    if (onLine) onLine("euddraft " + use->version + ": building " + edsFile().filename().string());
    return euddraft::build(use->exe, edsFile(), onLine);
}

}  // namespace stardraft
