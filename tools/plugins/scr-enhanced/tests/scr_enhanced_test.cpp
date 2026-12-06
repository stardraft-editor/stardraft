// SC:R Enhanced (src/mods/scr_enhanced.cpp), without game data: the script package after a map (read, written after
// a new archive with the padding that its MPQ needs, kept through a save that writes the archive again, refused when
// it is damaged, the file kept when the save fails), what an SC4J install folder has, the game's command line, and
// what the launcher, the script tool and the DevTools server print; script folders, TypeScript builds and the map's
// settings file. With an SC4J folder that has SC:R Enhanced (a second argument): its launcher and script tool, and a
// map that the tool packed, saved by StarDraft, then unpacked by the tool.
//
// usage: scr_enhanced_test <scratch dir> [<SC4J folder>]

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "stardraft/map_file.h"
#include "stardraft/mods/scr_enhanced.h"
#include "stardraft/process.h"

using namespace stardraft;
namespace fs = std::filesystem;
namespace se = stardraft::screnhanced;

static int failures = 0;
#define CHECK(cond, msg)                                     \
    do {                                                     \
        bool ok_ = (cond);                                   \
        std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", msg); \
        std::fflush(stdout);                                 \
        if (!ok_) ++failures;                                \
    } while (0)

static Bytes readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
static void writeAll(const fs::path& p, const Bytes& b) {
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
static void writeText(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o << s;
}
static std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
static void put16(Bytes& b, uint16_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
static void put32(Bytes& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}

// A trailer as the mod writes it: each file stored as it is (zero digests: StarDraft keeps them as bytes).
static se::ScriptTrailer makeTrailer(const std::vector<std::pair<std::string, std::string>>& files, uint16_t flags) {
    se::ScriptTrailer t;
    t.flags = flags;
    Bytes dir;
    put32(dir, uint32_t(files.size()));
    for (const auto& [name, text] : files) {
        t.body.insert(t.body.end(), text.begin(), text.end());
        put16(dir, uint16_t(name.size()));
        dir.insert(dir.end(), name.begin(), name.end());
        put32(dir, uint32_t(text.size())), put32(dir, uint32_t(text.size()));
        dir.insert(dir.end(), 32, 0);
    }
    t.body.insert(t.body.end(), dir.begin(), dir.end());
    t.directorySize = uint32_t(dir.size());
    t.fileCount = uint32_t(files.size());
    return t;
}

int main(int argc, char** argv) {
    if (argc < 2) return std::fprintf(stderr, "usage: scr_enhanced_test <scratch dir> [<SC4J folder>]\n"), 2;
    const fs::path dir = argv[1];
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string err;

    // --- The trailer -------------------------------------------------------------------------------------------------
    const Bytes chk = {'V', 'E', 'R', ' ', 2, 0, 0, 0, 205, 0};
    const std::vector<ArchiveFile> sounds = {{"staredit\\wav\\a.wav", Bytes(3000, 7)}};
    const fs::path plain = dir / "plain.scx";
    CHECK(writeMap(plain, chk, sounds, err), "1.1 a map is written");
    std::optional<se::ScriptTrailer> t;
    CHECK(se::readTrailer(plain, t, err) && !t, "1.2 a map without a script package has none");

    const se::ScriptTrailer pkg = makeTrailer({{"manifest.json", R"({"name":"t","main":"main.js","api":"1"})"},
                                               {"main.js", "function onStart() { log.info('hi'); }\n"},
                                               {"resources/a.bin", std::string("\x01\x02\x00\x03", 4)}},
                                              0);
    const fs::path scripted = dir / "scripted.sce";
    fs::copy_file(plain, scripted, fs::copy_options::overwrite_existing, ec);
    CHECK(se::appendTrailer(scripted, pkg, err), "1.3 a script package goes after the map");
    CHECK(se::readTrailer(scripted, t, err) && t && t->body == pkg.body && t->fileCount == 3 && !t->isProtected(), "1.4 it reads back the same");
    Bytes raw;
    CHECK(readMapChk(scripted, raw, err) && raw == chk, "1.5 the map opens with the package after it");

    // A save: the archive written again from its files, the package after it, over the file that was read.
    std::vector<ArchiveFile> files;
    CHECK(readMapFiles(scripted, files, err), "1.6 the archive's files read with the package after it");
    const Bytes chk2 = {'V', 'E', 'R', ' ', 2, 0, 0, 0, 206, 0};
    auto keep = [&](const se::ScriptTrailer& tr) {
        return [tr](const fs::path& written, std::string& e) { return se::appendTrailer(written, tr, e); };
    };
    CHECK(writeMap(scripted, chk2, files, err, keep(*t)), "1.7 a save writes the map with the package");
    CHECK(se::readTrailer(scripted, t, err) && t && t->body == pkg.body, "1.8 the package bytes stay the same after the save");
    CHECK(readMapChk(scripted, raw, err) && raw == chk2, "1.9 the saved map has the new scenario");
    files.clear();
    CHECK(readMapFiles(scripted, files, err) && std::any_of(files.begin(), files.end(), [&](const ArchiveFile& a) { return a.name == sounds[0].name && a.data == sounds[0].data; }),
          "1.10 the saved map keeps its other files");
    const Bytes saved = readAll(scripted);
    CHECK(std::memcmp(saved.data() + saved.size() - 8, "SCES\x1A\r\n\0", 8) == 0, "1.11 the file ends with the magic");

    // Protected scripts: the flag stays.
    const se::ScriptTrailer prot = makeTrailer({{"manifest.json", "{}"}, {"main.js", "x"}}, se::kProtectedFlag);
    const fs::path protFile = dir / "protected.scx";
    fs::copy_file(plain, protFile, fs::copy_options::overwrite_existing, ec);
    CHECK(se::appendTrailer(protFile, prot, err), "2.1 a protected package goes after the map");
    files.clear();
    readMapFiles(protFile, files, err);
    CHECK(se::readTrailer(protFile, t, err) && t && t->isProtected(), "2.2 it reads as protected");
    CHECK(writeMap(protFile, chk2, files, err, keep(*t)) && se::readTrailer(protFile, t, err) && t && t->isProtected() && t->body == prot.body,
          "2.3 a save keeps the protection and the bytes");

    // Damaged packages: refused, never read as none.
    auto damaged = [&](const char* what, const std::function<void(Bytes&)>& change) {
        Bytes b = readAll(scripted);
        change(b);
        std::optional<se::ScriptTrailer> d;
        std::string e;
        const bool ok = se::readTrailer(b, d, e);
        std::string msg = std::string("3.x ") + what + " is refused (" + e + ")";
        CHECK(!ok && !e.empty(), msg.c_str());
    };
    auto footer = [](Bytes& b) { return b.data() + b.size() - se::kFooterSize; };
    damaged("another version", [&](Bytes& b) { footer(b)[0] = 2; });
    damaged("an unknown flag", [&](Bytes& b) { footer(b)[2] = 0x1; });
    damaged("a size past the file", [&](Bytes& b) { footer(b)[19] = 0x7F; });
    damaged("a directory that does not add up", [&](Bytes& b) { footer(b)[8] += 1; });
    damaged("a file size that does not fit", [&](Bytes& b) {
        // (the first record's stored size: after the data, the count and the name)
        const size_t dirAt = b.size() - se::kFooterSize - pkg.directorySize;
        b[dirAt + 4 + 2 + 13] = 0xFF;
    });

    // A save whose package cannot be written keeps the file.
    const Bytes before = readAll(scripted);
    const bool failed = !writeMap(scripted, chk, files, err, [](const fs::path&, std::string& e) { return e = "no", false; });
    CHECK(failed && readAll(scripted) == before && !fs::exists(fs::path(scripted.string() + ".tmp")), "3.6 a failed save keeps the file as it was");

    // The padding: an archive whose header says that it is larger than the file gets zeros up to its end.
    {
        Bytes mpq(64, 0);
        mpq[0] = 'M', mpq[1] = 'P', mpq[2] = 'Q', mpq[3] = 0x1A, mpq[4] = 32;
        mpq[8] = 0x80;  // (archive size 128: 64 bytes past the end)
        mpq[16] = 32, mpq[20] = 48;  // (hash and block tables inside the file, 0 entries)
        Bytes out;
        CHECK(se::withTrailer(mpq, pkg, out, err) && out.size() == 128 + pkg.body.size() + se::kFooterSize, "4.1 the padding reaches the archive's end");
        std::optional<se::ScriptTrailer> back;
        CHECK(se::readTrailer(out, back, err) && back && back->body == pkg.body, "4.2 the padded package reads back");
        Bytes none(64, 0);
        CHECK(!se::withTrailer(none, pkg, out, err), "4.3 a file with no MPQ archive is refused");
    }

    // --- The install -------------------------------------------------------------------------------------------------
    const fs::path install = dir / "SC4J install";  // (a space in the name)
    fs::remove_all(install, ec);
    se::Install in;
    std::string problem;
    fs::create_directories(install, ec);
    CHECK(!se::findInstall(install, in, problem) && !problem.empty(), "5.1 an empty folder is not an install");
#ifdef _WIN32
    writeText(install / "SC4J.bat", "@echo off\n");
#else
    writeText(install / "SC4J", "#!/bin/sh\n");
#endif
    CHECK(!se::findInstall(install, in, problem), "5.2 a launcher without the runtime is not an install");
    writeText(install / "runtime" / "bin" / "sc4j-runtime.launch", "-XX:-UsePerfData\n\n-cp\n${APP_HOME}/lib/*\norg.fogofwarlabs.sc4j.runtime.RuntimeMain\n");
    CHECK(se::findInstall(install, in, problem) && in.modJar.empty(), "5.3 an install without SC:R Enhanced");
    writeText(install / "mods" / "scr-enhanced.jar", "PK");
    CHECK(se::findInstall(install, in, problem) && !in.modJar.empty(), "5.4 an install with SC:R Enhanced");
    std::vector<std::string> args;
    CHECK(se::runtimeArgs(in, dir / "a map.scx", 9339, args, err), "5.5 the game's command line");
    CHECK(args.size() == 13 && args[1] == "-Dsc4j.scr-enhanced.inspect=9339" && args[4] == u8(install / "runtime") + "/lib/*" &&
              args[6] == "--install" && args[10] == "--" && args[11] == "--ums" && args[12] == u8(dir / "a map.scx"),
          "5.6 the launch file's lines, the port, the mod and the map");
    CHECK(se::runtimeArgs(in, dir / "a map.scx", 0, args, err, true) && args.size() == 14 && args[9] == "--" && args[10] == "--melee" &&
              args[11] == u8(dir / "a map.scx") && args[12] == "--computer" && args[13] == "random",
          "5.8 a melee game against a computer");
    const std::vector<std::string> tool = se::scriptToolArgs(in, {"check", "C:\\a b\\script"});
#ifdef _WIN32
    CHECK(tool.size() == 5 && tool[0] == "cmd.exe" && tool[4].find("\"tool\" \"scr-enhanced\" \"script\" \"check\" \"C:\\a b\\script\"") != std::string::npos,
          "5.7 SC4J.bat runs through cmd.exe, each argument quoted");
#else
    CHECK(tool.size() == 6 && tool[1] == "tool" && tool[3] == "script" && tool[5] == "C:\\a b\\script", "5.7 the launcher with the tool's arguments");
#endif

    const std::vector<std::string> list = {"Mods in C:\\SC4J\\mods",
                                           "READY   scr                  scr.jar",
                                           "ERROR   scr-enhanced         scr-enhanced.jar",
                                           "        The mod needs the engine 0.3; this install has 0.2.",
                                           "WARNING demo                 demo.jar",
                                           "        Something else."};
    const se::ModState m = se::modState(list);
    CHECK(m.found && m.status == "ERROR" && m.reasons.size() == 1 && m.reasons[0].rfind("The mod needs", 0) == 0, "6.1 the mod's state and reasons");
    CHECK(!se::modState({"Mods in x", "READY   scr  scr.jar"}).found, "6.2 a mod that is not listed");
    CHECK(se::listsTool({"scr-enhanced         script               Writes, checks, packs and runs map scripts"}), "6.3 the script tool is listed");
    CHECK(!se::listsTool({"The mod scr-enhanced has no tools."}), "6.4 no tools");

    // --- Script folders ----------------------------------------------------------------------------------------------
    const fs::path js = dir / fs::path(u8"스크립트 js");  // (Korean and a space in the name)
    fs::remove_all(js, ec);
    writeText(js / "manifest.json", R"({"name": "t", "main": "start.js", "api": "1"})");
    se::ScriptProject sp;
    CHECK(se::readScriptProject(js, sp, problem) && !sp.typeScript && sp.scriptFolder == js && sp.mainFile == js / "start.js", "7.1 a script folder and its main script");
    const fs::path ts = dir / "ts project";
    fs::remove_all(ts, ec);
    writeText(ts / "tsconfig.json", "{}");
    CHECK(!se::readScriptProject(ts, sp, problem) && !problem.empty(), "7.2 a TypeScript project without script/manifest.json");
    writeText(ts / "script" / "manifest.json", R"({"name": "t", "main": "main.js", "api": "1"})");
    writeText(ts / "src" / "main.ts", "");
    CHECK(se::readScriptProject(ts, sp, problem) && sp.typeScript && sp.scriptFolder == ts / "script" && sp.mainFile == ts / "src" / "main.ts",
          "7.3 a TypeScript project: script/ is checked, src/main.ts is the main source");
    CHECK(!se::readScriptProject(dir / "nothing", sp, problem), "7.4 a folder that is not there");
    // A TypeScript project's build: tsc writes script/main.js from src/main.ts.
    se::ScriptProject jsProject;
    se::readScriptProject(js, jsProject, problem), se::readScriptProject(ts, sp, problem);
    CHECK(se::typeScriptBuild(sp) == se::Build::NotBuilt, "7.10 a TypeScript project without script/main.js is not built");
    writeText(ts / "script" / "main.js", "");
    writeText(ts / "src" / "types.d.ts", "");  // (a declaration file: no .js)
    const auto past = fs::last_write_time(ts / "script" / "main.js") - std::chrono::seconds(10);
    fs::last_write_time(ts / "src" / "main.ts", past, ec);
    fs::last_write_time(ts / "src" / "types.d.ts", fs::last_write_time(ts / "script" / "main.js") + std::chrono::seconds(10), ec);
    CHECK(se::typeScriptBuild(sp) == se::Build::Built, "7.11 a build newer than the .ts files (not the .d.ts) is built");
    fs::last_write_time(ts / "src" / "main.ts", fs::last_write_time(ts / "script" / "main.js") + std::chrono::seconds(10), ec);
    fs::path newer;
    CHECK(se::typeScriptBuild(sp, &newer) == se::Build::Older && newer == ts / "src" / "main.ts", "7.12 a .ts changed after the build");
    CHECK(se::typeScriptBuild(jsProject) == se::Build::Built, "7.13 a script folder needs no build");

    // The link of a map to its script folder: a file beside the map.
    const fs::path linkMaps = dir / "link" / fs::u8path("\xEB\xA7\xB5");  // (a Korean folder name)
    fs::create_directories(linkMaps, ec);
    const fs::path linkedMap = linkMaps / "My map.scx";
    se::Link linked;
    CHECK(se::linkFile(linkedMap) == linkMaps / "My map.screnhanced" && se::linkFile(linkMaps / "My map.sce") == se::linkFile(linkedMap),
          "7.5 the link file is beside the map, named as the map");
    fs::remove(se::linkFile(linkedMap), ec);
    CHECK(se::readLink(linkedMap, linked, err) && linked.folder.empty() && !linked.melee, "7.6 a map without a link file has no script folder");
    const fs::path linkedFolder = dir / "link" / "shared" / "My scripts";
    CHECK(se::writeLink(linkedMap, {linkedFolder, false}, err) && se::readLink(linkedMap, linked, err) && linked.folder == linkedFolder.lexically_normal(),
          "7.7 the link reads back as the folder");
    auto linkText = [&] {
        const Bytes b = readAll(se::linkFile(linkedMap));
        return std::string(b.begin(), b.end());
    };
    CHECK(linkText() == "{\"script\": \"../shared/My scripts\"}\n", "7.8 the folder is relative to the map's folder");
    writeText(se::linkFile(linkedMap), "not json");
    CHECK(!se::readLink(linkedMap, linked, err), "7.9 a link file that is not a JSON object is refused");
    writeText(se::linkFile(linkedMap), "{\"run\": \"melee\", \"assets\": [1, 2]}");
    CHECK(se::readLink(linkedMap, linked, err) && linked.folder.empty() && linked.melee, "7.14 a map with no script folder that runs as a melee game");
    CHECK(se::writeLink(linkedMap, {linkedFolder, true}, err) && linkText() == "{\"script\": \"../shared/My scripts\", \"run\": \"melee\", \"assets\": [1, 2]}\n",
          "7.15 the settings keep the fields that StarDraft does not know");
    CHECK(se::writeLink(linkedMap, {}, err) && linkText() == "{\"assets\": [1, 2]}\n", "7.16 no folder and UMS: only the other fields stay");
    writeText(se::linkFile(linkedMap), "{}");
    CHECK(se::writeLink(linkedMap, {}, err) && !fs::exists(se::linkFile(linkedMap)), "7.17 settings that are all the defaults remove the file");

    // --- The tool's output -------------------------------------------------------------------------------------------
    se::Finding f;
    CHECK(se::parseFinding("main.js:12: error: player is not defined", f) && f.file == "main.js" && f.line == 12 && f.error && f.message == "player is not defined",
          "8.1 an error with its line");
    CHECK(se::parseFinding("C:\\maps\\s\\bonus.js: warning: onStart is exported", f) && f.file == "C:\\maps\\s\\bonus.js" && f.line == 0 && !f.error,
          "8.2 a warning without a line, a Windows path");
    CHECK(!se::parseFinding("No problems in s.", f), "8.3 other lines are not findings");
    const std::vector<std::string> pack = {"Packed 1 scripts and 0 resources into C:\\out\\My map.sce.", "The map is enhanced-only: the scripts change the game.",
                                           "  main.js:12: Player.setMinerals"};
    CHECK(se::packedFile(pack) == "C:\\out\\My map.sce" && se::packedCompatibility(pack) == "enhanced-only", "8.4 the packed file and its compatibility");
    CHECK(se::packedCompatibility({"The map is compatible: the scripts do not change the game."}) == "compatible", "8.5 a compatible map");

    // --- DevTools ----------------------------------------------------------------------------------------------------
    CHECK(se::inspectListUrl(9339) == "http://127.0.0.1:9339/json/list", "9.1 the discovery list's address");
    const std::string reply = R"J([{"description":"SC:R Enhanced","devtoolsFrontendUrl":"devtools://devtools/bundled/js_app.html?experiments=true&v8only=true&ws=127.0.0.1:9339/abc","id":"abc","title":"SC:R Enhanced script (shared code)","type":"node","webSocketDebuggerUrl":"ws://127.0.0.1:9339/abc"}])J";
    CHECK(se::devtoolsUrl(reply) == "devtools://devtools/bundled/js_app.html?experiments=true&v8only=true&ws=127.0.0.1:9339/abc", "9.2 the target's DevTools address");
    CHECK(se::devtoolsUrl(R"([{"title":"node","devtoolsFrontendUrl":"x"}])").empty() && se::devtoolsUrl("not json").empty(), "9.3 no other target");
    const std::string http = se::devtoolsOverHttp(se::devtoolsUrl(reply), 51976);
    CHECK(http == "http://127.0.0.1:51976/devtools/js_app.html?experiments=true&v8only=true&ws=127.0.0.1:9339/abc" && se::devtoolsOverHttp("devtools://x", 1).empty(),
          "9.4 the DevTools address over the browser's HTTP");
    CHECK(se::newTabUrl(51976, http) == "http://127.0.0.1:51976/json/new?http%3A%2F%2F127.0.0.1%3A51976%2Fdevtools%2Fjs_app.html%3Fexperiments%3Dtrue%26v8only%3Dtrue%26ws%3D127.0.0.1%3A9339%2Fabc",
          "9.5 a new tab of the browser's remote debugging, its address encoded");
    CHECK(se::activePort("51976\n/devtools/browser/x\n") == 51976 && se::activePort("") == 0 && se::activePort("99999\n") == 0, "9.6 the port of DevToolsActivePort");
    const std::vector<std::string> blank = se::blankTabs(R"J([{"id":"A","type":"page","url":"about:blank"},{"id":"B","type":"page","url":"http://127.0.0.1:1/devtools/js_app.html"},{"id":"C","type":"service_worker","url":"about:blank"}])J");
    CHECK(blank.size() == 1 && blank[0] == "A", "9.7 the blank tabs of a browser");

    // --- An SC4J install (the second argument) -----------------------------------------------------------------------
    if (argc >= 3) {
        se::Install in;
        std::string problem;
        CHECK(se::findInstall(fs::u8path(argv[2]), in, problem) && !in.modJar.empty(), "10.1 the SC4J folder has SC:R Enhanced");
        auto run = [&](const std::vector<std::string>& args, std::vector<std::string>& lines) {
            lines.clear();
            return runProcess(args, in.root, [&](const std::string& l) { lines.push_back(l), std::printf("      | %s\n", l.c_str()); });
        };
        std::vector<std::string> lines;
        CHECK(run(se::launcherArgs(in, {"--list"}), lines) == 0 && se::modState(lines).found && se::modState(lines).status != "ERROR",
              "10.2 the launcher lists SC:R Enhanced without an error");
        CHECK(run(se::launcherArgs(in, {"tool", se::kModId}), lines) == 0 && se::listsTool(lines), "10.3 the mod has its script tool");
        const fs::path scripts = dir / "real scripts";
        fs::remove_all(scripts, ec);
        se::ScriptProject project;
        CHECK(run(se::scriptToolArgs(in, {"init", u8(scripts)}), lines) == 0 && se::readScriptProject(scripts, project, problem), "10.4 init makes a script folder");
        CHECK(run(se::scriptToolArgs(in, {"check", u8(scripts)}), lines) == 0, "10.5 its check has no errors");
        const fs::path packed = dir / "real packed.scx";
        fs::remove(packed, ec);
        CHECK(run(se::scriptToolArgs(in, {"pack", u8(plain), "--script", u8(scripts), "-o", u8(packed)}), lines) == 0,
              "10.6 pack writes a map with the scripts");
        const fs::path out = fs::u8path(se::packedFile(lines));
        CHECK(!out.empty() && se::readTrailer(out, t, err) && t && t->fileCount >= 2, "10.7 StarDraft reads the tool's package");
        files.clear();
        CHECK(t && readMapFiles(out, files, err) && writeMap(out, chk2, files, err, keep(*t)), "10.8 StarDraft saves the map with it");
        const fs::path unpacked = dir / "real unpacked";
        fs::remove_all(unpacked, ec);
        CHECK(run(se::scriptToolArgs(in, {"unpack", u8(out), "-o", u8(unpacked)}), lines) == 0 && fs::exists(unpacked / "manifest.json"),
              "10.9 the tool unpacks the map that StarDraft saved");
    }

    std::printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}
