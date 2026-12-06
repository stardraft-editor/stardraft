#pragma once

// SC:R Enhanced (https://github.com/fogofwarlabs/sc4j-scr-enhanced): a mod of SC4J that runs map scripts (JavaScript)
// in StarCraft: Remastered maps. A map's script package (manifest.json, the scripts, resources/) is stored after the
// map's MPQ archive, in a trailer that ends with "SCES" (ScriptStorageUtils.java of the mod). .sce maps (the mod only)
// and .scm and .scx maps (also for the game) have the same MPQ and CHK.
//
// The library's part: the trailer (a map that StarDraft saves keeps it), what an SC4J install folder has, the command
// lines of the mod's script tool and of the game, and what the tool and the DevTools server reply. The editor's part
// (Program options > Plugins > SC:R Enhanced, the rail's SC:R Enhanced page) is apps/editor/core/scr_enhanced.inc.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft::screnhanced {

// --- The script package after the map (the trailer) ------------------------------------------------------------------
//
// padding (zero bytes), data, directory (fileCount u32, then per file: nameSize u16, name, storedSize u32,
// originalSize u32, SHA-256 32 bytes), footer (version u16 = 1, flags u16, paddingSize u32, directorySize u32,
// trailerSize u64, magic "SCES" 1A 0D 0A 00), all little endian. trailerSize counts from the padding to the magic.

inline constexpr int kFooterSize = 28;
inline constexpr uint16_t kTrailerVersion = 1;
inline constexpr uint16_t kProtectedFlag = 0x2;            // protected scripts (the tool does not unpack them)
inline constexpr uint32_t kMaximumPadding = 0x1000000;     // the MPQ ranges of a map reach at most this far past it

struct ScriptTrailer {
    uint16_t flags = 0;
    Bytes body;                  // the data and the directory, as the map file has them (no padding, no footer)
    uint32_t directorySize = 0;  // the directory's bytes (at the end of `body`)
    uint32_t fileCount = 0;      // manifest.json, the scripts and the resources
    bool isProtected() const { return (flags & kProtectedFlag) != 0; }
};

// The trailer of a map file. True with `out` empty: the file has none (its last bytes are not the magic). False: the
// file ends with the magic, but its trailer is not one that SC:R Enhanced reads (another version, unknown flags,
// sizes that do not fit, padding that is not zero, a directory that does not add up); `error` says why.
bool readTrailer(const std::filesystem::path& file, std::optional<ScriptTrailer>& out, std::string& error);
bool readTrailer(const Bytes& file, std::optional<ScriptTrailer>& out, std::string& error);
// `map` with the trailer after it: the zero bytes that keep the MPQ's header, hash table and block table past the
// end of the map as zeros, then the trailer with a footer for that padding. False (`error`) when `map` has no MPQ
// archive or an MPQ table reaches more than kMaximumPadding bytes past it.
bool withTrailer(const Bytes& map, const ScriptTrailer& trailer, Bytes& out, std::string& error);
// The trailer after the map in `file` (a file that has no trailer: a map that writeMap wrote), then the file read
// again: false (`error`) when it does not give the same trailer back.
bool appendTrailer(const std::filesystem::path& file, const ScriptTrailer& trailer, std::string& error);

// --- The SC4J install ------------------------------------------------------------------------------------------------

inline constexpr const char* kModId = "scr-enhanced";  // the mod's id: mods/scr-enhanced.jar, `tool scr-enhanced`
inline constexpr const char* kScriptTool = "script";   // the mod's script tool
inline constexpr int kDefaultInspectPort = 9339;       // the DevTools server's port of `run --inspect`

struct Install {
    std::filesystem::path root;        // the folder with the launcher (SC4J.exe, SC4J.bat or SC4J)
    std::filesystem::path launcher;    // the launcher's console program: SC4J-cli.exe, else SC4J.bat (Windows); SC4J
    std::filesystem::path java;        // <root>/java/bin/java(.exe), else "java" (from PATH)
    std::filesystem::path launchFile;  // runtime/bin/sc4j-runtime.launch: the game's Java options
    std::filesystem::path modJar;      // mods/scr-enhanced.jar ("" when the mod is not installed)
};
// What the folder has. False (`problem`, a sentence for the user) when it has no launcher or no runtime: it is not
// an SC4J install. `out.modJar` is empty when the mod is not installed.
bool findInstall(const std::filesystem::path& root, Install& out, std::string& problem);
// The launcher with these arguments (SC4J.bat through cmd.exe, each argument quoted), for runProcess.
std::vector<std::string> launcherArgs(const Install& install, const std::vector<std::string>& args);
// `tool scr-enhanced script <args>`.
std::vector<std::string> scriptToolArgs(const Install& install, const std::vector<std::string>& args);
// The game on a map that is packed already (or has no scripts): Java with the lines of the launch file, the DevTools
// server's port as the system property sc4j.scr-enhanced.inspect when `inspectPort` > 0, then `--install <root> --mod
// <jar> -- --ums <map>` (`melee`: `--melee <map> --computer random`). False (`error`) when the launch file cannot be
// read.
bool runtimeArgs(const Install& install, const std::filesystem::path& map, int inspectPort, std::vector<std::string>& out,
                 std::string& error, bool melee = false);

// A mod in the output of `--list`: "<STATUS> <id> <jar>", then its reasons indented.
struct ModState {
    bool found = false;
    std::string status;                // READY, WARNING or ERROR (the launcher's names)
    std::vector<std::string> reasons;  // the reasons of a warning or an error, as the launcher says them
};
ModState modState(const std::vector<std::string>& listLines, const std::string& modId = kModId);
// Whether the output of `tool <mod>` lists the tool: "<mod> <tool> <description>".
bool listsTool(const std::vector<std::string>& toolLines, const std::string& modId = kModId, const std::string& tool = kScriptTool);

// --- Script folders --------------------------------------------------------------------------------------------------

// A script folder (manifest.json, main.js, ...) or a TypeScript project (tsconfig.json, src/main.ts, script/: the
// folder that tsc fills and the tool packs).
struct ScriptProject {
    std::filesystem::path folder;        // the folder that the map is linked to
    std::filesystem::path scriptFolder;  // the folder that check, run and pack read
    std::filesystem::path mainFile;      // the manifest's main script; a TypeScript project: src/main.ts
    std::filesystem::path builtMain;     // the manifest's main script in scriptFolder (a TypeScript project: tsc writes it)
    bool typeScript = false;
};
// False (`problem`) when the folder has no manifest.json (a script folder) or tsconfig.json and script/manifest.json
// (a TypeScript project).
bool readScriptProject(const std::filesystem::path& folder, ScriptProject& out, std::string& problem);
// A TypeScript project's build (tsc in the project folder writes script/ from src/; StarDraft does not run it):
// NotBuilt, script/ has no main script (builtMain); Older, a .ts in src/ changed after the newest .js in script/
// (`newer`: that .ts); else Built. A script folder: Built.
enum class Build { Built, NotBuilt, Older };
Build typeScriptBuild(const ScriptProject& project, std::filesystem::path* newer = nullptr);

// The map's SC:R Enhanced settings: a file beside the map, named as the map without its extension and ".screnhanced"
// ("My map.scx", "My map.sce": "My map.screnhanced"), so that the map, its scripts and the settings move together
// (another computer, a repository):
//   {"script": "My map scripts", "run": "melee"}
// "script": the script folder, relative to the map's folder (a folder on another drive: a full path); none, the map
// has no scripts. "run": how Run starts the map, "ums" (Use Map Settings, the default) or "melee" (against a computer).
// Fields that StarDraft does not know are kept.
inline constexpr const char* kLinkExtension = ".screnhanced";
std::filesystem::path linkFile(const std::filesystem::path& map);
struct Link {
    std::filesystem::path folder;  // the script folder, as a full path; empty: none
    bool melee = false;            // Run starts a melee game
};
// The map's settings; true with an empty Link when the map has no file. False (`error`): the file is not a JSON object.
bool readLink(const std::filesystem::path& map, Link& link, std::string& error);
// Writes the map's file (the folder relative to the map's folder when it can be), with the other fields of the file
// that is there; settings that are all the defaults remove the file.
bool writeLink(const std::filesystem::path& map, const Link& link, std::string& error);

// --- What the script tool prints -------------------------------------------------------------------------------------

// A line of `check`: "<file>:<line>: <error|warning>: <message>" (no ":<line>" when the finding has no line).
struct Finding {
    std::string file;
    int line = 0;  // 0: none
    bool error = false;
    std::string message;
};
bool parseFinding(const std::string& line, Finding& out);
// From the output of `pack` and `run`: the file that it wrote ("Packed 1 scripts and 0 resources into <file>."), and
// the map's compatibility ("enhanced-only" or "compatible"). Empty when the output does not say it.
std::string packedFile(const std::vector<std::string>& lines);
std::string packedCompatibility(const std::vector<std::string>& lines);

// --- DevTools --------------------------------------------------------------------------------------------------------

// The discovery list's address on the port (http://127.0.0.1:<port>/json/list), and the DevTools address
// (devtoolsFrontendUrl) of its target "SC:R Enhanced script" in a reply; empty when the reply has none.
std::string inspectListUrl(int port);
std::string devtoolsUrl(const std::string& jsonList);
// A browser does not open a devtools:// address that another program gives it (its command line, or a new tab of
// its remote debugging): it opens one only from its own address bar. The browser that StarDraft starts with remote
// debugging (a profile of its own) serves its DevTools over HTTP, and opens that address:
// http://127.0.0.1:<browserPort>/devtools/js_app.html with the query of `devtoolsUrl` (its ws=...). Empty when
// `devtoolsUrl` has no query.
std::string devtoolsOverHttp(const std::string& devtoolsUrl, int browserPort);
// The browser's remote debugging address that opens `url` in a new tab (a PUT): http://127.0.0.1:<port>/json/new?<url,
// percent-encoded>.
std::string newTabUrl(int browserPort, const std::string& url);
// The port in a profile's DevToolsActivePort file (the browser writes it with --remote-debugging-port=0): its first
// line; 0 when it has none.
int activePort(const std::string& fileText);
// The ids of the tabs that show about:blank in the reply of a browser's /json/list (the first tab of a browser that
// StarDraft started: closed when DevTools opens in a tab of its own).
std::vector<std::string> blankTabs(const std::string& jsonList);

}  // namespace stardraft::screnhanced
