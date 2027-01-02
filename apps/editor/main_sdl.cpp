// StarDraft's editor on Windows (StarDraft 2.exe), macOS and Linux (SDL3, Dear ImGui through apps/kit_sdl). It compiles
// the portable core (core/core.inc, research/ports/MAC-BUILD-PLAN.md step 6), then the SDL shell: the host seam
// (shell_sdl.inc), the root view (sdl_main_view.inc), the functions the core still needs from the program
// (sdl_pending.inc, each marked until it is in the core) and the workspaces (sdl_*.inc).
//
// usage: stardraft_editor [map] [--install <folder>] [--size <w>x<h>] [--scale <s>]
//        stardraft_editor [map] --snapshot <out.png> [--size <w>x<h>] [--scale <s>]
//
// --snapshot: draws one frame without a window (SDL_VIDEODRIVER=offscreen needs no display), writes it, exits.
// --silent: a test run that drives the window plays no sound (a snapshot plays none either).
// --log: the Log is open; --build: Build runs first (a snapshot then shows its lines in the Log).
// --theme light|dark, --accent <n>, --lang <code>: the theme, the accent and the language for this run (not saved).
// --drop <file>: the file is dropped on the window first (as a drop, or a map that Finder opens on macOS), after
// --workspace (in the Assets workspace a sound imports); the status bar's text goes to the output.
// --check <name> (more than one --check can be given): what a part of the program set up, as text after the snapshot.
// Each part prints only for its own names and says nothing for the others: window (what the window and the look are;
// macOS: a hidden window of its own), menus (the menu bar), dock (the Dock and Finder parts on macOS).
// Windows: --send-crash <folder> sends a crash's report (the crashed program starts it); --crash-test crashes on purpose.
// --update-test <zip> [options]: Check for updates' install with a zip on this computer (sdl_updates.inc), for a test.
// A map given while the program is open goes to the open program (not in a test run: a snapshot or --silent).
// The StarCraft install: --install, then STARDRAFT_INSTALL, the folder chosen before, then the usual folders of each
// system (core/install_search.inc; on Windows Blizzard's registry entries first); when none opens, a banner on the start
// page asks for the folder (Browse).

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef __APPLE__
#include "mac_input.h"  // the trackpad's scrolls, smart zoom, swipes and scroll phases (mac_input.mm)
#include <dlfcn.h>  // (sdl_soak.inc: the memory of the process and of its Metal device)
#include <mach/mach.h>
#endif
#include "mac_window.h"  // macOS's document window and look (mac_window.mm; elsewhere its functions do nothing)
#include "mac_dock.h"  // the Dock, Finder and the Settings window (mac_dock.mm; on Windows and Linux they do nothing)
#include "mac_dist.h"  // macOS: Quick Look's tile colors, the maps in Spotlight, --check bundle (mac_dist.mm; elsewhere nothing)
#include "map_preview.h"  // apps/quicklook: a map's picture without a GPU (sdl_dist.inc: --check preview)
#include <stb_image.h>  // (shell_sdl.inc shellDecodeImage: a PNG for an establishing shot)
#if !defined(_WIN32) && !defined(__APPLE__)
#define STARDRAFT_XDG 1  // Linux and the BSDs: the free desktops' parts (desktop_xdg.h; sdl_xdg.inc, sdl_window.inc)
#include "desktop_xdg.h"
#endif

#include <algorithm>
#include <atomic>
#include <bit>
#include <cctype>
#include <charconv>  // (core/prefs.inc: std::from_chars; GCC 12 does not include it with the others)
#include <chrono>
#include <future>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>  // (core/stamps.inc: the time custom terrain is saved)
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <unordered_set>
#include <memory>
#include <mutex>
#include <numeric>  // (core/views_classic_page.inc: std::iota; MSVC does not include it with the others)
#include <optional>
#include <random>
#include <set>
#include <span>  // (core/views_map_props.inc: mapSizes)
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>
#include <climits>
#include <cwctype>
#include <thread>
#include <unordered_map>

#include "canvas.h"
#include "view.h"
#include "wintypes.h"
#include "text_codec.h"
#include "http.h"  // apps/common: one HTTPS request (core/feedback_send.inc: Send in Report feedback)
#include "canvas_imgui.h"
#include "sdl_host.h"
#include "skin.h"
#include "core/tr.h"
#include "shell.h"
#include "install.h"  // apps/common: the registry's install folders (Windows)
#include "http.h"  // apps/common: the GitHub requests (core/releases.inc)
#include "update.h"  // apps/common: the self-update's file steps (core/releases.inc, sdl_updates.inc)
#include "crash_report.h"  // apps/common: the crash handler and sending reports (core/releases.inc, shell_sdl_win.inc)
#include "websocket.h"  // apps/common: the shared maps' connection (sdl_collab.inc)
#include "stardraft/collab.h"
#include "instance.h"  // apps/common: one program for all maps (shell_sdl_win.inc, sdl_xdg.inc)
#ifdef _WIN32
#include "file_types.h"  // apps/common: the files that open with StarDraft 2 (shell_sdl_win.inc)
#include <dwmapi.h>      // the dark title bar (shell_sdl_win.inc)
#include <shellapi.h>    // the elevated start (shell_sdl_win.inc)
#include <commctrl.h>    // SetWindowSubclass: a palette window's drag (shell_sdl_win.inc)
#include <psapi.h>       // the working set (sdl_soak.inc: --script stats)
#include <dxgi1_4.h>     // the GPU memory (sdl_soak.inc: --script stats)
#else
#include <cerrno>
#include <signal.h>  // kill (shell_sdl_win.inc)
#include <unistd.h>  // getpid (shell_sdl_win.inc: the processes that still run)
#endif
#include "build_stamp.h"  // apps/common: the build's commit and time (core/releases.inc, shell_sdl.inc)
#include "dialog.h"  // apps/kit: the map pages' pickers (sdl_map_pages.inc)
#include "label.h"  // apps/kit: the block dialog's text (core/views_classic_batch.inc)
#include "link.h"   // apps/kit: the Classic trigger head's comment (core/views_classic_triggers.inc)
#include "progress_bar.h"  // apps/kit: the map image export's progress (core/map_image.inc)
#include "text_field.h"  // apps/kit: the search boxes (core/views_search.inc)
#include "rich_field.h"  // apps/kit: the game text editor (core/views_game_text.inc)
#include "dropdown.h"  // apps/kit: the palette's dropdown (core/views_search.inc)
#include "check_box.h"  // apps/kit: the players and forces page (core/views_players.inc)
#include "slider.h"  // apps/kit: the volume and the generator's sliders (core/views_options.inc, core/views_new_page.inc)
#include "tab_strip.h"  // apps/kit: the tabs of Program options (core/views_options.inc)
#include "list_view.h"  // apps/kit: the palette and the Locations list (sdl_panels.inc)
#include "button.h"  // apps/kit: the View button (sdl_panels.inc)
#include "tree_view.h"  // apps/kit: the Triggers workspace's tree (core/views_triggers_tree.inc)
#include "scroll_view.h"  // apps/kit: the release notes' scrolling (core/views_changelog.inc)
#include "badge.h"    // apps/kit: File > Import a project (core/views_import_project.inc)
#include "card.h"
#include "stepper.h"
#include "form.h"  // apps/kit: Sprite properties (core/views_sprite_props.inc)
#include "core/html_view.h"  // the HTML view: the release notes (core/views_changelog.inc)
#include "res/ui_icons.h"
#include "stardraft/commands.h"
#include "stardraft/classic_text.h"  // the Classic triggers as text (core/views_classic_text.inc)
#include "stardraft/dat_checks.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_preview.h"
#include "stardraft/dat_extras.h"
#include "stardraft/dat_units.h"  // the converted values on the Data form (core/data_model.inc)
#include "stardraft/new_map.h"  // (core/map_layers.inc: the scratch map of the layers' terrain outside of the map)
#include "stardraft/help.h"  // the help pages (core/views_help.inc)
#include "stardraft/campaign_values.h"  // core/saved_values.inc
#include "stardraft/project_import.h"
#include "stardraft/editor.h"
#include "stardraft/area_measurement.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_mod.h"
#include "stardraft/iscript.h"  // a mod's animation scripts (core/data_scripts.inc)
#include "stardraft/firegraft.h"  // a mod's .fgp file (core/data_model.inc)
#include "stardraft/mod_changes.h"      // core/views_mod_lens.inc
#include "stardraft/mission_choices.h"  // core/views_mod_rows.inc
#include "stardraft/ui_screen.h"
#include "stardraft/mod_campaign.h"  // the missions of a mod (core/views_mod_campaign.inc)
#include "stardraft/mod_files.h"  // the files of a mod on top of the game's (core/data_overlays.inc, core/views_mod_files.inc)
#include "stardraft/mod_interface.h"  // a mod's cursors, resource icons and player colors (core/data_interface.inc)
#include "stardraft/mod_wires.h"  // a mod's wireframes (core/data_wires.inc)
#include "stardraft/mod_art.h"  // a mod's graphics (core/data_art.inc)
#include "stardraft/sfx_list.h"  // a mod's sounds (core/data_sounds.inc)
#include "stardraft/mod_data.h"  // maps with a mod (core/mod_maps.inc)
#include "stardraft/mod_loader.h"
#include "stardraft/project_build.h"
#include "stardraft/eptrace.h"  // epTrace's report (core/project_page.inc)
#include "stardraft/game_watch.h"  // the map in a running StarCraft (core/game_watch.inc)
#include "stardraft/game_data.h"
#include "stardraft/game_time.h"  // frames and seconds (core/views_ai_scripts.inc, core/views_data_pictures.inc, core/views_value_pop.inc)
#include "stardraft/mods/cmbw.h"
#include "stardraft/mods/cmbw_table_edit.h"
#include "stardraft/mods/terrain_rules.h"
#include "stardraft/mods/tile_join.h"
#include "stardraft/mods/tile_match.h"
#include "stardraft/mods/tile_sets.h"
#include "stardraft/hd_assets.h"
#include "stardraft/isom_lay.h"      // (core/views_timeline.inc)
#include "stardraft/video_writer.h"  // (sdl_timeline_video.inc)
#include "stardraft/history_walk.h"  // (core/views_map_history.inc, core/views_timeline.inc)
#include "stardraft/player_colors.h"  // the player color picker (core/views_color_pop.inc)
#include "stardraft/msqc.h"  // the triggers' keys and buttons (core/project_build.inc)
#include "stardraft/pathing.h"
#include "stardraft/pathing_regions.h"
#include "stardraft/png_writer.h"  // File > Export map image (core/map_image.inc, sdl_map_image.inc)
#include "stardraft/portraits.h"  // the portraits' clips (core/data_pictures.inc)
#include "stardraft/previews.h"  // the terrain and doodad pictures (sdl_pictures.inc)
#include "stardraft/drawing.h"
#include "stardraft/trigger_text_fx.h"  // a text's effect as it plays (core/views_triggers_pane.inc)
#include "stardraft/trigger_cards.h"  // the button sets of the command cards (core/views_command_card.inc)
#include "stardraft/trigger_menus.h"  // the message lines' places (core/views_text_menu.inc)
#include "stardraft/sprites.h"  // the image player (core/data_pictures.inc)
#include "stardraft/bullet_sim.h"  // ... and its bullets
#include "stardraft/renderer.h"
#include "stardraft/scene.h"
#include "stardraft/settings.h"
#include "stardraft/terrain.h"
#include "stardraft/terrain_mirror.h"
#include "stardraft/creep.h"
#include "stardraft/map_gen.h"  // the Melee generator (core/views_new_page.inc, sdl_new_page.inc)
#include "stardraft/remix_run.h"  // the Remix brush's fill (core/remix_tool.inc)
#include "stardraft/terrain_gen.h"  // the New page's previews (core/views_new_page.inc)
#include "stardraft/terrain_stamp.h"  // the user's terrain stamps (core/stamps.inc)
#include "stardraft/bridges.h"  // the Terrain tool strip's Bridge (core/terrain_shapes.inc)
#include "stardraft/passages.h"  // Tools > Cosmonarchy > Ramp and bridge mapper (core/views_passages.inc)
#include "stardraft/ramps.h"    // and its Ramp
#include "stardraft/tileset.h"
#include "stardraft/process.h"  // the agents' programs (sdl_options.inc)
#include "stardraft/triggers.h"  // the Triggers workspace's model (core/views_triggers_tree.inc)
#include "stardraft/units.h"
#include "stardraft/webp_image.h"
#include "stardraft/wireframes.h"  // the Display section's wireframes (core/views_data_display.inc)

using namespace stardraft;
namespace fs = std::filesystem;
namespace draw = stardraft::draw;
namespace kit_sdl = stardraft::kit_sdl;

// Test runs play no sound: the user may be at the computer (the Windows program's gSilent, main.cpp).
bool gSilent = false;
bool gDemoRun = false;  // --demo: a recording for a video (tools/demo_video.py): the Log names no hardware of this computer
// A snapshot run: no message box waits for the user (errors go to the status bar and the log).
bool gNoBoxes = false;
bool gFailDeviceArg = false;  // --fail-device: the graphics device is not made (a test of a computer without one)
// --noactivate: a test with real windows that never take the focus or come to the front (sdl_window_test.inc).
bool gNoActivate = false;
// --keysfromopener: a snapshot's pop-out gets its keys and typed text from the window under it, as SDL gives them on
// Windows (SdlHost::setSnapshotKeysFromOpener).
bool gKeysFromOpener = false;

// The portable core (the same files the Windows program includes, in the same order, core_check.cpp).
#include "core/core.inc"

// The SDL shell: the root view and the map view, the functions the core needs, the other workspaces' stand-ins, and the
// host seam (shell.h).
#include "sdl_main_view.inc"
#include "sdl_bar_frame.inc"  // a kit scroll bar beside a core view that scrolls itself (the pages and the lists)
#include "sdl_palette_float.inc"  // the floating palettes: a mode's palette in a window of its own (core/views_palette_float.inc)
#include "sdl_panel_windows.inc"  // the minimap and the Inspector in windows of their own, the panel tabs' menu
#include "sdl_palette_panels.inc"  // the palette panels: palettes of their own in windows of their own, of a map tab
#include "sdl_pending.inc"
#include "sdl_feedback_name.inc"  // what a right click is on, for Report feedback
#include "sdl_menus.inc"
#include "sdl_soak.inc"  // --script: a long session's inputs from a file, the memory and the undo steps
#include "sdl_native_menus.inc"  // macOS: the menu bar and the context menus are the system's (mac_menus.mm)
#include "sdl_popshot.inc"  // a value's pop-out in a snapshot (--trigpop, --classictrig with a value)
#include "sdl_files.inc"  // the Files workspace's page and its sounds (core/views_files.inc)
#include "sdl_start.inc"  // the start page (core/views_start.inc)
#include "sdl_map_pages.inc"  // the map pages: Properties, Players and forces, Data (core/views_map_pages.inc and its views)
#include "sdl_new_page.inc"  // the New page (core/views_new_page.inc)
#include "sdl_project.inc"  // the Project workspace and the project commands (core/views_project.inc, core/project_page.inc)
#include "sdl_window.inc"  // the main window as the system's document window, the system's look (mac_window.h)
#include "sdl_options.inc"  // Program options and Report feedback (core/views_options.inc, core/views_feedback.inc)
#include "sdl_map_dialogs.inc"  // Unit and Location properties, the text prompt, the quick picker and the map's menu
#include "sdl_floating_card.inc"  // (the panels over the map: Overlays, Symmetry options, Mining simulation, Measure)
#include "sdl_inspector.inc"  // the Inspector's pictures, its actions and its place in the frame
#include "sdl_selection_bar.inc"  // the actions of the selection, at the bottom of the map
#include "sdl_symmetry_options.inc"
#include "sdl_notes.inc"  // Notes: the text field on the map
#include "sdl_overlays_panel.inc"  // (View > Display > Display options)
#include "sdl_light_card.inc"  // (Tools > Edit mod lighting)
#include "sdl_decorate_card.inc"  // (Tools > Decorate terrain > Options, the map's menu: Decorate...)
#include "sdl_simulation.inc"  // Tools > Simulate mining and combat: a live game run by StarDraft's simulation (experimental)
#include "sdl_pathing_fix.inc"  // (Suggest a fix: the card)
#include "sdl_area_measure.inc"  // Terrain's Measure tools: the Measure card and the check
#include "sdl_map_pick.inc"  // Select on the map: the card over the map while a trigger value is selected (core/map_pick.inc)
#include "sdl_map_image.inc"  // File > Export map image: the picture drawn in parts with the map's renderer (core/map_image.inc)
#include "sdl_briefing.inc"  // the Briefing workspace's page (the edit model is core/views_briefing.inc)
#include "sdl_data.inc"  // the Data workspace (the model is core/data_list.inc and core/views_data*.inc; the tables are the stock .dat files)
#include "sdl_mod_files.inc"  // the Files page of a mod (core/views_mod_files.inc)
#include "sdl_classic_table.inc"  // Map data's Table view (the model is core/classic_table.inc)
#include "sdl_tips.inc"  // the hover tooltips (core/views_tip.inc)
#include "sdl_build.inc"  // Build's parts of this system (core/project_build.inc)
#include "sdl_ai_scripts.inc"  // the AI scripts workspace (core/views_ai_scripts.inc)
#include "sdl_triggers.inc"  // the Triggers workspace (the tree, the pane and the block picker are core/views_triggers_*.inc; the model core/triggers_model.inc)
#include "sdl_history.inc"  // Undo, Redo and Edit > Undo history (the model is core/undo_history.inc)
#include "sdl_timeline_video.inc"  // its Export video
#include "sdl_timeline.inc"  // View > Panels > Timeline: its menus and Restore (the strip and the playback are core/views_timeline.inc)
#include "sdl_collab.inc"  // File > Shared map: shared maps (include/stardraft/collab.h)
#include "sdl_shot_state.inc"  // a snapshot's input lines: what the workspace holds after each input
#include "sdl_updates.inc"  // Help > Check for updates, the crash reports' choice (core/releases.inc)
#include "sdl_help.inc"  // Help > Documentation and F1: the help window (core/views_help.inc)
#include "sdl_dock.inc"  // the Dock and Finder (macOS), the sounds dropped in the Assets workspace
#include "shell_sdl.inc"
#include "sdl_cursor_check.inc"  // --cursors: the window's cursors at some points, as text (a snapshot run)
#include "sdl_dist.inc"  // what a map that opens gives the system (macOS: Quick Look, Spotlight), and --check
#include "sdl_xdg.inc"  // Linux and the BSDs: the recently used files, Build's notification and progress, --check desktop
#include "shell_sdl_win.inc"  // the Windows parts: the crash handler, the map files, one program for all maps
#include "sdl_scmscx.inc"  // File > Import from SCMSCX: search and download maps from scmscx.com
#include "sdl_mcp.inc"

namespace {

// The StarCraft install: --install, STARDRAFT_INSTALL, the folder the user chose before (the setting StarCraftFolder),
// then the usual folders of this system (core/install_search.inc). The first folder whose game data opens is the install.
// The search (the folders that nobody named) takes a StarCraft 1.16.1 folder only when it finds no Remastered, which has
// all the art.
// Returns false when none opens; the start page's banner then asks for the folder (browseInstallFolder). lastErr is the first error the
// game data gave for a folder that exists (CASC's text), so a damaged install says why.
bool openInstall(const std::string& given, std::string& lastErr) {
    std::vector<fs::path> candidates;
    if (!given.empty()) candidates.push_back(given);
    if (fs::path e = envPath("STARDRAFT_INSTALL"); !e.empty()) candidates.push_back(e);
    // (Windows: the Windows program's install.txt first, so both programs use one install)
    if (const fs::path f = sdlWindowsInstallFile(); !f.empty())
        if (std::ifstream in(f); in) {
            std::string dir;
            std::getline(in, dir);
            if (!dir.empty()) candidates.push_back(fs::path(widen(dir)));
        }
    std::wstring saved;
    if (prefs::text(L"StarCraftFolder", saved) && !saved.empty()) candidates.push_back(saved);
    const size_t named = candidates.size();
#ifdef _WIN32
    // Blizzard's registry entries, then the usual folders (as the Windows program searches).
    for (const fs::path& p : stardraft::platform::registryInstallFolders()) candidates.push_back(p);
    for (const fs::path& p : installCandidatesOf(InstallSystem::Windows, {})) candidates.push_back(p);
#else
#ifdef __APPLE__
    const InstallSystem system = InstallSystem::Mac;
#else
    const InstallSystem system = InstallSystem::Linux;
#endif
    if (const fs::path h = homeFolder(); !h.empty()) {
        candidates.push_back(h / "scmirror");  // the developer's mirror of the install
        for (const fs::path& p : installCandidatesOf(system, h)) candidates.push_back(p);
    }
#endif
    std::error_code ec;
    std::vector<fs::path> classic;  // (the 1.16.1 folders of the search: last)
    const auto opens = [&](const fs::path& t) {
        std::string err;
        if (gState.data.open(t, err)) return gInstallInUse = t, setLearnedSampleFolder(t / "Maps"), true;
        if (lastErr.empty()) lastErr = err;
        return false;
    };
    for (size_t i = 0; i < candidates.size(); ++i)
        for (const fs::path& t : installTries(candidates[i])) {
            if (!fs::is_directory(t, ec)) continue;
            if (i >= named && stardraft::isClassicInstall(t)) classic.push_back(t);
            else if (opens(t)) return true;
        }
    for (const fs::path& t : classic)
        if (opens(t)) return true;
    return false;
}

// The StarCraft folder for the next starts: the settings' StarCraftFolder (and on Windows the Windows program's
// install.txt, so both programs use one install).
void saveInstallFolder(const fs::path& t) {
    prefs::setText(L"StarCraftFolder", t.wstring());
    if (const fs::path f = sdlWindowsInstallFile(); !f.empty()) {
        std::error_code ec;
        fs::create_directories(f.parent_path(), ec);
        std::ofstream(f) << narrow(t.wstring());
    }
}
// The StarCraft folder that the user picked while no game data is open (the start page's Browse, or Program options):
// the game data opens from it (or from the install in it), and it is saved for the next starts. False: that folder has
// no game data.
bool useInstallFolder(const std::string& picked);
// The start page's banner when no install was found: Browse opens the folder dialog. A folder with game data opens
// it, and the banner goes; else the banner says that the folder has none, and stays.
// Either button takes either kind of folder: StarCraft's first, then a mod's (the banner's other button).
bool modFolderPicked(const std::string& picked, std::wstring& note) {
    const fs::path in = cmbwInstallNear(fs::path(widen(picked)));
    if (in.empty()) return false;
    std::string err;
    if (!cmbwFolderOpens(in, err)) return note = shellTr(L"Could not read the game data in this folder:") + L" " + trMessage(err), true;
    useCmbwFolder(in);
    note.clear();
    gStartView.installNote.clear();
    gStartView.invalidate();
    return true;
}
void installFolderPicked(const std::string& picked) {
    if (picked.empty()) return;  // (cancelled: the banner stays)
    if (useInstallFolder(picked)) return;
    std::wstring note = L"That folder has no StarCraft game data.";
    if (modFolderPicked(picked, note) && note.empty()) return;
    gStartView.installNote = note;
    gStartView.invalidate();
}
// The banner's Modded StarCraft folder: a mod's folder (the mod's maps then open with its own game files), else
// StarCraft's.
void modInstallPicked(const std::string& picked) {
    if (picked.empty()) return;
    std::wstring note;
    if (modFolderPicked(picked, note)) {
        if (!note.empty()) gStartView.installNote = note, gStartView.invalidate();
        return;
    }
    if (useInstallFolder(picked)) return;
    gStartView.installNote = L"That folder has no modded StarCraft that StarDraft 2 can read.";
    gStartView.invalidate();
}
void browseInstallFolder() { installFolderPicked(narrow(shellPickFolder(shellTr(L"Select StarCraft folder")))); }
void browseModFolder() { modInstallPicked(narrow(shellPickFolder(shellTr(L"Select modded StarCraft folder")))); }
// The plugin was unloaded (Program options > Plugins) and no game data is open (the start looked for none): the install
// is looked for now; none found: the start page's banner asks for the folder, as at a start.
void ensureGameData() {
    if (gDataOk) return;
    std::string err;
    if (openInstall("", err)) {
        gDataOk = true, gDataError.clear();
        gStartView.dataError.clear(), gStartView.installMissing = false;
        cmbwKeepSd();  // (1.16.1's MPQs: SD art only)
    } else {
        gDataError = "No StarCraft install found: select the StarCraft folder, or start with --install <folder>, or STARDRAFT_INSTALL";
        gStartView.installMissing = true;
        gStartView.dataError = trMessage(err);
    }
    if (gRoot) gRoot->relayout(), gRoot->invalidate();
    gStartView.invalidate();
}
// A file dropped on the window, or (macOS) opened from Finder: the Windows program's drop (core/documents.inc), after the
// save question for the open map (SDL has one tab).
// In the Assets workspace a sound imports into the map (sdl_dock.inc); in a mod's Wireframes or Interface tab a picture replaces the open one; in Notes mode a picture goes on the map.
// `mod`: the mod that a map opens in, as the drop started (each file of a drop comes by itself, and the first one's tab is active then).
void dropFile(const std::string& utf8, const fs::path& mod) {
    // A stardraft:// invite link that macOS gives (SDL's URL handler sends it as a drop): it is not a file.
    if (utf8.rfind("stardraft:", 0) == 0) return openAny(fs::path(widen(utf8)));
    if (sdlModMapsDrop(fs::path(widen(utf8)))) return;
    if (sdlAssetsDrop(fs::path(widen(utf8))) || sdlWiresDrop(fs::path(widen(utf8))) || sdlInterfaceDrop(fs::path(widen(utf8))) || sdlArtDrop(fs::path(widen(utf8))) || sdlNotesDrop(fs::path(widen(utf8))) || sdlElementsDrop(fs::path(widen(utf8)))) return;
    openDropped({fs::path(widen(utf8))}, [&](const fs::path& f) { openAny(f, mod); });
}
void dropFile(const std::string& utf8) { dropFile(utf8, openModHere()); }

// The main window without --size: w x h in the system's points (on a Retina display of macOS 2 pixels each, as the
// Windows program's 1600 x 1000 at 100 %), at most 90 % of the display's free area, in its middle.
void fitMainWindow(int w, int h) {
    SDL_Window* win = gHost ? gHost->mainWindow() : nullptr;  // (not SDL_GetWindows' first: that is the newest window)
    SDL_Rect area{};
    if (!win || !SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(win), &area) || area.w <= 0 || area.h <= 0) return;
    SDL_SetWindowSize(win, std::min(w, area.w * 9 / 10), std::min(h, area.h * 9 / 10));
    SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(win)), SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(win)));
}

// The game's own data when it is not open (Cosmonarchy mode opens only the mod's): the Ramp and bridge mapper's tileset
// outside Cosmonarchy mode.
bool openGameDataNow() {
    if (gState.data.isOpen()) return true;
    std::string err;
    return openInstall("", err);
}

bool useInstallFolder(const std::string& picked) {
    if (picked.empty()) return false;
    std::string err;
    std::error_code ec;
    for (const fs::path& t : installTries(fs::path(widen(picked))))  // (UTF-8)
        if (fs::is_directory(t, ec) && gState.data.open(t, err)) {
            gInstallInUse = t;
            setLearnedSampleFolder(t / "Maps");
            if (!gSilent) saveInstallFolder(t);  // (tests never change the user's settings)
            gDataOk = true, gDataError.clear();
            gStartView.dataError.clear(), gStartView.installMissing = false, gStartView.installNote.clear();
            cmbwKeepSd();  // (1.16.1's MPQs: SD art only)
            if (gRoot) gRoot->relayout(), gRoot->invalidate(), gRoot->map.invalidate();
            gStartView.invalidate();
            setMessage(L"Set StarCraft folder");
            return true;
        }
    return false;
}

// The PNG of the window's pixels, from the snapshot's texture (RGBA8, as the snapshot makes it).
bool writeSnapshot(SDL_GPUDevice* device, SDL_GPUTexture* tex, int w, int h, const std::string& out) {
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    ti.size = uint32_t(w * h * 4);
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device, &ti);
    if (!tb) return false;
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src{};
    src.texture = tex, src.w = uint32_t(w), src.h = uint32_t(h), src.d = 1;
    SDL_GPUTextureTransferInfo dst{};
    dst.transfer_buffer = tb;
    SDL_DownloadFromGPUTexture(copy, &src, &dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(device, true, &fence, 1);
    SDL_ReleaseGPUFence(device, fence);
    Image img;
    img.width = w, img.height = h;
    const uint8_t* p = static_cast<const uint8_t*>(SDL_MapGPUTransferBuffer(device, tb, false));
    if (!p) {  // (the download did not map: no picture)
        SDL_ReleaseGPUTransferBuffer(device, tb);
        return false;
    }
    img.rgba.assign(p, p + size_t(w) * size_t(h) * 4);
    SDL_UnmapGPUTransferBuffer(device, tb);
    SDL_ReleaseGPUTransferBuffer(device, tb);
    for (size_t i = 3; i < img.rgba.size(); i += 4) img.rgba[i] = 255;
    return writePng(out.c_str(), img);
}

}  // namespace
bool shellOpenGameData() { return openGameDataNow(); }  // (core/views_passages.inc)

// The graphics driver and the video card in use, for the Log and Program options > Graphics ("Vulkan, NVIDIA GeForce
// GTX 770"; "" before the device).
std::wstring sdlGraphicsInUse() {
    if (!gRenderer || !gRenderer->device()) return L"";
    const std::string d = gRenderer->driverTried();
    std::wstring out = d == "vulkan" ? L"Vulkan" : d == "direct3d12" ? L"Direct3D 12" : d == "warp" ? L"software (WARP)" : d == "metal" ? L"Metal" : widen(d);
    const char* name = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(gRenderer->device()), SDL_PROP_GPU_DEVICE_NAME_STRING, nullptr);
    if (name && *name) out += L", " + widen(name);
    return out;
}

// Windows: a start whose window did not show (a video card's driver that stopped: an old GeForce's Direct3D 12 stopped
// the whole computer, 0.8.5): the next starts do not try its driver. gpu-start.txt (next to the crashes folder) names
// the driver while the start tries it (each try, written to the disk first) and while the window shows its first
// frames; not while the map loads between them (a long load that the user ends is not the driver's). It goes when the
// frames show, the program ends, or a crash report is written after the device was made (a crash in a try keeps it:
// the next start does not try that driver). gpu-skip.txt keeps the drivers left out, one a line (Program options >
// Graphics takes the chosen one out, Automatic all). Not for test runs, nor when STARDRAFT_GPU_DRIVER asks for one.
// gpu-cards.txt keeps the video cards that all have Direct3D 12 at feature level 12_0 (Renderer::d3d12Cards) after a
// start that made the Direct3D 12 device: the next start does not ask the same cards again, nor make a device only to
// see that it can. A start that made another driver's device removes it. Also for --kpi (tools/kpi.py gives it a
// LOCALAPPDATA of its own).
#ifdef _WIN32
fs::path sdlCrashFolder();  // (shell_sdl_win.inc)
extern bool gKpi;           // (--kpi, below)
namespace gpustart {
bool on = false;
std::wstring note;   // (the Log's line about a driver left out)
Uint64 madeAt = 0;
std::string driver;  // the driver of the device (made)
HANDLE owner = nullptr;  // the start's mutex while its mark is on (before)
fs::path folder() {
    const fs::path c = sdlCrashFolder();
    return c.empty() ? fs::path() : c.parent_path();
}
bool known(const std::string& d) { return d == "direct3d12" || d == "vulkan" || d == "warp"; }
// (on the disk at once: a computer that stops right after and is reset keeps it)
void writeNow(const wchar_t* name, const std::string& text) {
    std::error_code ec;
    fs::create_directories(folder(), ec);
    HANDLE f = CreateFileW((folder() / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD wrote = 0;
    WriteFile(f, text.data(), DWORD(text.size()), &wrote, nullptr);
    FlushFileBuffers(f);
    CloseHandle(f);
}
void mark(const char* d) {
    if (on) writeNow(L"gpu-start.txt", std::string(d) + "\n");
}
void removeMark() {
    std::error_code ec;
    fs::remove(folder() / "gpu-start.txt", ec);
}
std::vector<std::string> skipList() {
    std::vector<std::string> out;
    std::ifstream in(folder() / "gpu-skip.txt");
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (known(line) && std::find(out.begin(), out.end(), line) == out.end()) out.push_back(line);
    }
    return out;
}
void writeSkips(const std::vector<std::string>& list) {
    if (list.empty()) {
        std::error_code ec;
        fs::remove(folder() / "gpu-skip.txt", ec);
        return;
    }
    std::string text;
    for (const std::string& d : list) text += d + "\n";
    writeNow(L"gpu-skip.txt", text);
}
std::string cardsRead;  // (gpu-cards.txt at the start)
void readCards(render::Renderer& r) {
    std::ifstream in(folder() / "gpu-cards.txt");
    std::getline(in, cardsRead);
    if (!cardsRead.empty() && cardsRead.back() == '\r') cardsRead.pop_back();
    r.setKnownD3d12Cards(cardsRead);
}
void before(render::Renderer& r) {
    if (gKpi && gSilent && !folder().empty() && !std::getenv("STARDRAFT_GPU_DRIVER")) readCards(r);
    // (STARDRAFT_GPU_START_TEST: a --noactivate test of this, with its own LOCALAPPDATA)
    if ((gSilent && !(gNoActivate && std::getenv("STARDRAFT_GPU_START_TEST"))) || std::getenv("STARDRAFT_GPU_DRIVER") || folder().empty()) return;
    // (one start at a time: a second one while the first starts (a double click again) leaves its mark as it is)
    owner = CreateMutexW(nullptr, TRUE, L"Local\\StarDraftGpuStart");
    if (!owner || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (owner) CloseHandle(owner), owner = nullptr;
        return;
    }
    on = true;
    std::vector<std::string> skips = skipList();
    std::string last;
    {
        std::ifstream in(folder() / "gpu-start.txt");
        std::getline(in, last);
    }
    if (!last.empty() && last.back() == '\r') last.pop_back();
    if (known(last) && std::find(skips.begin(), skips.end(), last) == skips.end()) {
        skips.push_back(last);
        writeSkips(skips);
        note = tr(L"The last start with ") + widen(last) + tr(L" did not show the window. StarDraft no longer uses that driver. Change it in Program options > Appearance.");
    }
    std::string skip;
    for (const std::string& d : skips) skip += (skip.empty() ? "" : ",") + d;
    r.setSkippedDrivers(skip);
    r.setTryHook(mark);
    readCards(r);
}
void made(const render::Renderer& r) {  // (the device works: the map loads with no mark)
    madeAt = SDL_GetTicks(), driver = r.driverTried();
    // (the cards as they are now, when createDevice asked them and it is not what the file has)
    if (on || (gKpi && gSilent && !folder().empty())) {
        if (driver != "direct3d12") {
            std::error_code ec;
            if (!cardsRead.empty()) std::filesystem::remove(folder() / "gpu-cards.txt", ec);
        } else if (!r.d3d12Cards().empty() && r.d3d12Cards() != cardsRead)
            writeNow(L"gpu-cards.txt", r.d3d12Cards() + "\n");
    }
    if (on) {
        SDL_WaitForGPUIdle(r.device());  // (the card did its first work, with the mark on: it can stop the computer a moment later)
        removeMark();
    }
}
Uint64 presentingAt = 0;
void presentingNow() {  // (just before the window shows: its first frames)
    presentingAt = SDL_GetTicks();
    if (on && !driver.empty()) mark(driver.c_str());
}
void ended() {  // (the program ends as it should: its driver did not stop the computer)
    if (!on) return;
    on = false;
    removeMark();
    if (owner) ReleaseMutex(owner), CloseHandle(owner), owner = nullptr;
}
void crashed(const std::string& report) {  // (a crash report: in a driver's try the mark stays, so the next start does not try that driver)
    // A crash while the frames are drawn: the driver's device stopped (a video card whose Direct3D 12 stops on some
    // frames: SDL's GPU calls then fail), so the next starts do not use that driver (Program options > Graphics). Also a
    // crash inside the driver at any other time, as on a thread of its own (crash report #399: NVIDIA's Vulkan).
    if (madeAt != 0 && !gSilent && known(driver) && !std::getenv("STARDRAFT_GPU_DRIVER") && !folder().empty() &&
        (kit_sdl::drawingFrame() || stardraft::platform::crashInGraphicsDriver(report, driver))) {
        std::vector<std::string> skips = skipList();
        if (std::find(skips.begin(), skips.end(), driver) == skips.end()) skips.push_back(driver), writeSkips(skips);
    }
    if (on && madeAt != 0) ended();
}
void shown(long long frames) {  // (each turn: 10 frames and 5 seconds with the window. 60 frames alone go by in one second)
    if (!on || frames < 10 || SDL_GetTicks() - presentingAt < 5000) return;
    ended();
    if (!note.empty()) shellLogLine(note);
}
}  // namespace gpustart
void sdlGpuStartCrashed(const std::string& report) { gpustart::crashed(report); }  // (shell_sdl_win.inc: crashWritten)
// Program options > Graphics: the chosen driver ("": Automatic, all of them) is no longer left out.
void sdlGpuUnskip(const std::string& d) {
    if (gpustart::folder().empty()) return;
    std::vector<std::string> list = gpustart::skipList();
    std::erase_if(list, [&](const std::string& s) { return d.empty() || s == d; });
    gpustart::writeSkips(list);
}
#else
namespace gpustart {
void before(render::Renderer&) {}
void made(const render::Renderer&) {}
void presentingNow() {}
void shown(long long) {}
void ended() {}
}  // namespace gpustart
void sdlGpuUnskip(const std::string&) {}
#endif

#include "sdl_window_test.inc"  // --noactivate, --frames, --wintest: tests of the real window

// The window's frames (SdlHost::setFrameClock): after an event, a timer or posted work the windows paint as before; when
// nothing happens, only what moves by itself gets frames. 0: every window each frame (a press or a drag on the map, a
// pan, the spray, a live game, the map loading, its images or pathing still coming, a build, a sound that plays, the
// Data pictures that move; the window tests count frames); else the units' idle animations paint the map view at the
// game's speed; -1: nothing moves (the program draws nothing until the next event).
int sdlFrameClockOwn();
// Program options > Appearance > Show system diagnostics (the setting ShowDiagnostics; not saved in a test): the status
// bar's frames a second (the frames that went to the window in the last second: the program paints only when something
// changes, so few while nothing moves) and the memory in use (the working set). Made again once a second.
bool& diagnosticsFlag() {
    static bool v = [] {
        bool on = false;
        if (!gSelfTest && !gSettingsOff) prefs::flag(L"ShowDiagnostics", on);
        return on;
    }();
    return v;
}
bool diagnosticsOn() { return diagnosticsFlag(); }
uint64_t gDiagnosticsMs = 0;  // (the last text's time; 0: none yet since the option went on)
void setDiagnostics(bool on) {
    diagnosticsFlag() = on;
    if (!gSelfTest && !gSettingsOff) prefs::setNumber(L"ShowDiagnostics", on ? 1 : 0);
    gDiagnosticsText.clear(), gDiagnosticsMs = 0;
}
// The diagnostics' text, made again when a second has gone since the last one (the frames since then; the first one has
// no frames a second yet); the milliseconds until the next one (-1: off).
int sdlDiagnosticsClock() {
    static long long lastFrames = 0;
    uint64_t& lastMs = gDiagnosticsMs;
    if (!diagnosticsOn() || !gHost || !gRoot) return -1;
    const uint64_t now = SDL_GetTicks();
    if (lastMs && now - lastMs < 1000) return int(1000 - (now - lastMs));
    const long long frames = gHost->presentedFrames();
    const double fps = lastMs ? double(frames - lastFrames) * 1000.0 / double(now - lastMs) : -1;
    const double mb = sdlWorkingSetMb();
    wchar_t t[96];
    if (fps >= 0 && mb >= 0) std::swprintf(t, 96, L"%.0f FPS  \x00b7  %.0f MB", fps, mb);
    else if (fps >= 0) std::swprintf(t, 96, L"%.0f FPS", fps);
    else if (mb >= 0) std::swprintf(t, 96, L"%.0f MB", mb);
    else t[0] = 0;
    if (gDiagnosticsText != t) gDiagnosticsText = t, gRoot->status.invalidate();
    lastMs = now, lastFrames = frames;
    return 1000;
}
void diagnosticsRefresh() { sdlDiagnosticsClock(); }
int sdlFrameClock() {
    const int own = sdlFrameClockOwn(), diag = sdlDiagnosticsClock();
    return own == 0 || diag < 0 ? own : own < 0 ? diag : std::min(own, diag);
}
int sdlFrameClockOwn() {
    if (gFramesArg > 0 || !gWinTestMap.empty()) return 0;
    if (gState.dirty || gState.drag != Drag::None || gSprayOn || simBarShown() || gLoading.on || gBuilding) return 0;
    if (gRoot && gRoot->map.panning) return 0;
    const bool mapShown = gRoot && gWorkspace == Workspace::Map && gState.ed && gState.ed->isOpen();
    if (mapShown && ((gRenderer && gRenderer->stats().imagesPending > 0) || pathOverlayBusy() || (pathingAnyOn() && gPathing.job.valid()) || pathingFixBusy()))
        return 0;
    if (gSdlPreview.stream && SDL_GetTicks() - gSdlPreview.started < gSdlPreview.ms + 500) return 0;  // (its button: Stop, then Play)
    if ((gSdlSfx.stream && !gSdlSfx.paused && gWorkspace == Workspace::Data) || gSdlDataMoving) return 0;  // (a sound's bar)
    if (mapShown && timelineBusy()) return timelineRepaint(), 16;  // (the timeline: the playback, a drag)
    // (Options > Fun mode: particles and pops; only while the map view has a size: it is what moves them on)
    if (mapShown && funModeBusy() && gRoot->map.width() > 0 && gRoot->map.height() > 0) return gRoot->map.invalidate(), 16;
    if (mapShown && (((gState.animate || gState.animateSprites) && !gAnims.empty()) || modLightMoves())) {  // (one game tick each 42 ms: only the map view paints)
        const uint64_t gone = animNowMs() - gAnimLast;
        if (gone < kTickMs) return int(kTickMs - gone);
        gRoot->map.invalidate();
        return int(kTickMs);
    }
    // (moving water or lava in the view: in SD only when its colors move on, in HD at the units' speed; not in a window
    // in the background)
    if (mapShown && gRoot->map.shown() && gRoot->map.width() > 0 && gRoot->map.height() > 0 && gState.animateWater && gRenderer && gRenderer->stats().terrainMoves && SDL_GetKeyboardFocus()) {
        const double step = gRenderer->stats().terrainStep > 0 ? gRenderer->stats().terrainStep * 1000 : double(kTickMs);  // (ms)
        const uint64_t now = animNowMs(), at = uint64_t(double(now) / step);
        if (at != uint64_t(double(gTerrainPainted) / step)) gRoot->map.invalidate();
        return std::max(1, int(std::ceil(double(at + 1) * step - double(now))));
    }
    return -1;
}

// STARDRAFT_START_TIME=1 prints how long each stage of the start took (for speed work).
// --kpi (tools/kpi.py): "kpi: startup <ms>" when the first frame is there (from the process's start), and after each
// input of a script "kpi: <verb> input <ms> frame <ms>" (the input's time without its input lines, then the frame's).
bool gKpi = false;
double processAgeMs() {
#ifdef _WIN32
    FILETIME created{}, exited{}, kernel{}, user{}, now{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        GetSystemTimePreciseAsFileTime(&now);
        const auto ticks = [](const FILETIME& f) { return (uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
        return double(ticks(now) - ticks(created)) / 10000.0;  // (100 ns ticks)
    }
#endif
    static const auto start = std::chrono::steady_clock::now();  // (else: since the first call, early in main)
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void startLap(const char* stage) {
    static const bool on = std::getenv("STARDRAFT_START_TIME") != nullptr;
    static auto last = std::chrono::steady_clock::now();
    if (!on) return;
    const auto now = std::chrono::steady_clock::now();
    std::fprintf(stderr, "  start: %-22s %7.1f ms\n", stage, std::chrono::duration<double, std::milli>(now - last).count());
    last = now;
}

int main(int argc, char** argv) {
    startLap("before main");
    processAgeMs();  // (its clock's start, where the system does not say when the process started: --kpi)
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // --update-test <zip> [options]: the update's install with a zip on this computer (sdl_updates.inc), then the end.
    if (argc > 2 && std::string(argv[1]) == "--update-test")
        return sdlUpdateTest(fs::path(widen(argv[2])), std::vector<std::string>(argv + 3, argv + argc));
    std::string passagesArg;  // --passages: a passages file the tools use, for a snapshot (Program options' Ramp and bridge mappings)
    std::string driverArg;  // --driver
    std::string mapArg, snapshot, installArg, modeArg, workspaceArg, newPageArg, dialogArg, dataArg, ctArg, themeArg, langArg, trigArg, trigSelArg, briefArg, dropArg, aiArg;
    int accentArg = -1;
    gSelfPath = argc > 0 ? argv[0] : "";  // (Restart now starts it again, sdl_options.inc)
    bool ctTextArg = false;
    bool rectArg = false, customArg = false, solidArg = false, previewArg = false, logArg = false, buildArg = false, trigCodeArg = false;
    int trigPopArg = -1;  // --trigpop: the value whose pop-out shows (sdl_popshot.inc); -2: a text's words; -100 - n: the variable form's field n
    std::string textPopArg;  // --textpop: a game text pop-out in the snapshot (sdl_data.inc)
    std::string palViewArg;  // --palview: the palette's view items (list, icons, sprites, normal, large), comma separated
    bool pieArg = false;  // --pie: the pie palette open (Terrain mode), the mouse to the right of its middle
    bool loadingArg = false;  // --loading: the map's loading view as the open left it (its steps), for a snapshot
    std::uint32_t restartPid = 0;  // --restart <pid> (Program options > Language): the old program, which ends first
    bool cmbwArg = false;  // --cmbw: a new Cosmonarchy BW map first (core/cmbw.inc; a map argument then opens in its data), for a snapshot
    bool untitledArg = false;  // --untitled: a new unsaved project (as the Win32 program's screenshot run starts with), for a snapshot
    bool edgeDragArg = false;  // --edgedrag: a drag at the map view's edge scrolls the map, as text after the snapshot
    bool midPanArg = false;  // --midpan: Options > Middle mouse click and hold (Pan map, Drag map), as text after the snapshot
    bool cursorsArg = false;  // --cursors: the cursors at some points, as text after the snapshot (sdl_cursor_check.inc)
    bool settingsArg = false;  // --settings <file>: a snapshot reads the settings in it (gSettingsFileArg, shell_sdl.inc)
    // --check <name> (one or more times): checks as text after the snapshot. Each part of the program looks only for
    // its own names (hasCheck) and prints its lines; a name that no part knows prints a WRONG line. menus: the menu
    // bar's items and keys (sdl_native_menus.inc); window: what the window and the look are (sdl_window.inc); dock: the
    // Dock and Finder parts (sdl_dock.inc); bundle, spotlight, preview:<dir>: what a map gives the system (sdl_dist.inc);
    // settings, update, crashes, filetypes: what an update keeps (sdl_updates.inc).
    std::vector<std::string> checkArgs;
    auto hasCheck = [&checkArgs](const char* name) { return std::find(checkArgs.begin(), checkArgs.end(), name) != checkArgs.end(); };
    // --key, --type, --click, --drag, --move, --wait: keys pressed, text typed, left clicks and drags and moves of the
    // mouse before the snapshot, in their order (sdl_menus.inc: sdlShotInputNext): the option's letter (k, t, c, d, m,
    // w) and its value.
    std::vector<std::pair<char, std::string>> inputArgs;
    std::vector<std::string> rclickArgs;  // --rclick: right clicks before the snapshot (sdl_menus.inc: sdlRightClickShot)
    std::vector<std::string> commandArgs;  // --command: menu commands run before the snapshot (sdl_menus.inc: sdlCommandShot)
    std::string saveAsArg;  // --saveas: the save round-trip (core/map_commands.inc: mapSaveRoundTrip)
    std::string importArg;      // --importproject <file>|<folder>: File > Import a project with the recommended choices (core/views_import_project.inc)
    std::string gameStopArg;    // --gamestop (sdl_build.inc)
    std::string newProjectArg;  // --newproject: a new project in that folder (core/project_page.inc: createProject)
    std::string mapModArg, gameModArg, exportModArg;  // --gamemod: File > Mod > New mod in that empty folder (a mod is there: Open mod); --exportmod: Export mod into that folder
    std::string newProjectMapArg;  // --newprojectmap: the open map becomes a project in that folder (its values move)
    int width = 1600, height = 1000;
    bool sizeArg = false;
    float scaleArg = 0;
    bool noInstallArg = false;  // --noinstall
    std::string pickInstallArg;  // --pickinstall
    std::string pickModArg;      // --pickmod
    bool devArg = false;         // --dev-features
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--snapshot") snapshot = next();
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &width, &height), sizeArg = true;
        else if (a == "--scale") scaleArg = float(std::atof(next().c_str()));
        else if (a == "--install") installArg = next();
        else if (a == "--public") gAsPublic = true;  // (a test: as a public build before 1.0, ids.inc features10)
        else if (a == "--dev-features") devArg = true;  // (a test of the features of 1.0)
        else if (a == "--mcp-session") gMcpSession = fs::u8path(next());
        else if (a == "--clipboard") {  // a file: the clipboard's text in a test (shell_sdl.inc shellClipboardText); a Copy writes it
            gClipboardFile = next();
            std::ifstream in(fs::u8path(gClipboardFile), std::ios::binary);
            gClipboardArg.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        else if (a == "--noinstall") noInstallArg = true;  // no StarCraft install is searched for (the start page's banner asks for it), for a snapshot
        else if (a == "--pickmod") pickModArg = next();  // a folder: the banner's Modded StarCraft folder picks it, for a snapshot
        else if (a == "--pickinstall") pickInstallArg = next();  // a folder: the start page's Browse picks it (the folder dialog's answer), for a snapshot; "found": the folder that the search finds
        else if (a == "--mode") modeArg = next();  // a mode's name (units, terrain, doodads, sprites, locations), for a snapshot
        else if (a == "--modscreen") gModScreens.selected = "rez\\" + next() + ".ui.json";  // the Screens page of a mod: which screen, for a snapshot
        else if (a == "--workspace") workspaceArg = next();  // a workspace's name (map, data, triggers, project...), for a snapshot
        else if (a == "--data") dataArg = next();  // tab:entry (units:0, images:239, strings:5): the Data workspace opens it, for a snapshot
        else if (a == "--trig") trigArg = next();  // root:index[:child...]: the Triggers workspace selects that node, for a snapshot
        else if (a == "--trigsel") trigSelArg = next();  // an action of the selected trigger: it is selected, for a snapshot
        else if (a == "--trigpop") {  // n or text: the pop-out of value n of the selected block (--trigsel), or of its text's words, shows, for a snapshot
            const std::string n = next();
            trigPopArg = n == "text" ? -2 : n.rfind("var:", 0) == 0 ? -100 - std::atoi(n.c_str() + 4) : std::atoi(n.c_str());  // (var:<field>: the variable form's field)
        }
        else if (a == "--textpop") textPopArg = next();  // rename, tooltip or unitname: that game text pop-out shows (sdl_data.inc), for a snapshot
        else if (a == "--trigcode") trigCodeArg = true;  // the Triggers workspace's code pane on (not saved), for a snapshot
        else if (a == "--classictext") ctTextArg = true;  // the Classic triggers page's code pane (Edit triggers as text) in the snapshot, at the selected trigger
        else if (a == "--classictext-plus") ctTextArg = true, gDock.triggerSyntax = 1;  // ... in the TrigEdit+ syntax
        else if (a == "--classictext-plain") ctTextArg = true, gDock.triggerColors = gDock.triggerLines = false;  // ... without colors and line numbers
        else if (a == "--classictrig") ctArg = next();  // trigger:kind:entry[:value] (2:1:0): the Classic triggers page selects it (and shows the value's pop-out), for a snapshot
        else if (a == "--aiscripts") aiArg = next();  // demo[:block]: the AI scripts workspace with a demo script, that block selected, for a snapshot
        else if (a == "--briefing") briefArg = next();  // row[:ms]: the Briefing page selects that row of the first briefing, the preview at that time, for a snapshot
        else if (a == "--newpage") newPageArg = next();  // classic, eud or cosmonarchy: the New map page for that kind; generate: with Noise and Melee, for a snapshot
        else if (a == "--dialog") dialogArg = next();  // options, feedback, newproject, prompt or listpick (--size its size), or blockpick, blockhelp:<block id>, unitprops, locprops, quick, valuepop[:number|:colors|:text|:code|:code:put|:sound], about, message, message:build, message:delete, error or tip: that view is the snapshot
        else if (a == "--rect") rectArg = true;  // Terrain mode's Rectangle (the Tiles panel), for a snapshot
        else if (a == "--kpi") gKpi = true;  // the startup's and each scripted input's times (tools/kpi.py)
        else if (a == "--custom") customArg = true;  // Terrain mode's Custom (the Custom list), for a snapshot
        else if (a == "--histbox") {  // tiles (or mouse,rx,ry): the state line's tilehist=, for a test
            const std::string v = next();
            if (std::sscanf(v.c_str(), "mouse,%d,%d", &gHistBox[1], &gHistBox[2]) == 2) gHistBox[0] = -2;
            else std::sscanf(v.c_str(), "%d,%d,%d,%d", &gHistBox[0], &gHistBox[1], &gHistBox[2], &gHistBox[3]);
        }
        else if (a == "--solid") solidArg = true;  // Terrain mode's Solid (the terrain list, Rectangle's tools), for a snapshot
        else if (a == "--scriptpreview") previewArg = true;  // the Project page's script preview on (not saved), for a snapshot
        else if (a == "--log") logArg = true;  // the Log open (View > Panels > Log), for a snapshot
        else if (a == "--gamestop") gameStopArg = next();  // <line>,<code>: as if StarCraft stopped with that EUD error at that line of the triggers' code, for a snapshot
        else if (a == "--build") buildArg = true;  // Build (Ctrl+B) runs first: its lines go to the Log; a snapshot waits for its end
        else if (a == "--importproject") importArg = next();
        else if (a == "--newprojectmap") newProjectMapArg = next();  // a folder: File > Project > Convert map to project makes the project Sample from the open map in it, and its unit values move (PRJ-85), for a snapshot
        else if (a == "--gamemod") gameModArg = next();  // for a snapshot
        else if (a == "--mapmod") mapModArg = next();  // a mod's folder: the map opens with it (File > Mod > Open map with mod), for a snapshot
        else if (a == "--exportmod") exportModArg = next();  // (after the input)
        else if (a == "--newproject") newProjectArg = next();  // a folder: File > Project > New EUD map makes the project Sample (a new map) in it, for a snapshot
        else if (a == "--saveas") saveAsArg = next();  // a file: File > Save as saves the map there, then it is compared with the map that opens from it, for a snapshot
        else if (a == "--command") commandArgs.push_back(next());  // a command by name (view.towns, view.grid...) as its menu item runs it, for a snapshot
        else if (a == "--theme") themeArg = next();  // light, dark, system (macOS: the system's), dominion, templar or swarm: the theme for this run (not saved), for a snapshot
        else if (a == "--accent") {  // the accent's number (theme::kAccents), or system (macOS: the system's accent color), for a snapshot
            const std::string n = next();
            accentArg = n == "system" ? -2 : std::atoi(n.c_str());
        }
        else if (a == "--lang") langArg = next();  // en, ko, es, ru, zh, fr, pt or de: the language for this run (not saved), for a snapshot
        else if (a == "--drop") dropArg = next();  // a file dropped on the window (as from Finder on macOS), for a snapshot
        else if (a == "--silent") gSilent = true;
        else if (a == "--demo") gDemoRun = true;  // a demo video: no video card in the Log
        else if (a == "--fail-device") gFailDeviceArg = true;  // the graphics device is not made, as on a computer without one (a test)
        else if (a == "--settings") gSettingsFileArg = widen(next()), settingsArg = true;  // a settings file: the run reads it as a start reads the user's (a snapshot saves nothing in it), for a snapshot
        else if (a == "--stamps") gStampsFolderArg = widen(next());  // a folder: the custom terrain's folder of this run (shell_sdl.inc: shellStampsFolder), for a test
        else if (a == "--legacyhive") gLegacyHiveArg = widen(next());  // Windows: a registry file in place of HKCU for the settings of the builds before the settings file (with --settings), for a snapshot
        else if (a == "--keysfromopener") gKeysFromOpener = true;  // a snapshot: a pop-out's keys come from the window under it (as on Windows)
        else if (a == "--noactivate") gNoActivate = true;  // a real window that never takes the focus (a test: sdl_window_test.inc)
        else if (a == "--frames") gFramesArg = std::atoll(next().c_str());  // with --noactivate: the program ends after that many frames
        else if (a == "--wintest") gWinTestMap = next(), gNoActivate = true;  // a map: the real window's checks (sdl_window_test.inc)
        else if (a == "--hovertest") gHoverTest = true, gNoActivate = true;  // with a map: the frames while the mouse moves over it (sdl_window_test.inc)
        else if (a == "--rowkeytest") gRowKeyTest = true, gNoActivate = true;  // with a map: the number row's keys of an AZERTY keyboard pick the players (sdl_window_test.inc)
        else if (a == "--wintest-fullscreen") gWinTestFull = true;  // with --wintest: full screen on and off too (sdl_window_test.inc)
        else if (a == "--palview") palViewArg = next();  // list, icons, sprites, normal, large (comma separated): the palette's view of the mode, for a snapshot
        else if (a == "--immersive") gState.funMode = true, gState.immersiveLevel = std::clamp(std::atoi(next().c_str()), 1, 4);  // <strength>: Immersive mode on, for a snapshot
        else if (a == "--loading") loadingArg = true;  // the loading view of the map that opened, with its steps, for a snapshot
        else if (a == "--pie") pieArg = true;  // the pie palette (hold Space in Terrain mode) open, the mouse at a slice, for a snapshot
        else if (a == "--restart") restartPid = std::uint32_t(std::strtoul(next().c_str(), nullptr, 10));  // the old program's process id (sdl_options.inc)
        else if (a == "--passages") passagesArg = next();  // a passages file (.scpass) for the Ramp brush and the Bridge tool, for a snapshot
        else if (a == "--recolor") {  // a recolor line the map shows (Tools > Cosmonarchy > Recolor preview with Keep on), for a snapshot
            stardraft::cmbw::parseRecolorLine(next(), recolorPreview().value);
            recolorPreview().keep = true;
        } else if (a == "--cmbwstart") gCmbwForced = true;  // the mod installed, the start page (its Cosmonarchy map card), for a snapshot
        else if (a == "--cmbwfolder") {  // <folder>: the mod's data from this Cosmonarchy folder (Prerelease, Release or their parent), for a snapshot
            if (const fs::path in = stardraft::cmbw::installIn(fs::u8path(next())); !in.empty()) stardraft::cmbw::useInstall(in);
        }
        else if (a == "--cmbw") cmbwArg = gCmbwForced = true;  // a new Cosmonarchy BW map (the start page's button) before the map argument opens, for a snapshot
        else if (a == "--collablock") gCollabShotLocked = true;  // the open map's triggers are locked as in a collaborative session, for a snapshot
        else if (a == "--untitled") untitledArg = true;  // a new project that is not saved yet (core/documents.inc), for a snapshot
        else if (a == "--edgedrag") edgeDragArg = true;
        else if (a == "--midpan") midPanArg = true;  // the middle button's pan and drag of the map as text, after the snapshot
        else if (a == "--cursors") cursorsArg = true;  // the map view's and a text field's cursors as text, after the snapshot
        else if (a == "--check") checkArgs.push_back(next());  // a check's name (checkArgs): its lines after the snapshot
        else if (a == "--bind") {  // --bind <command id>=<keys>: the command's keys for this run ("file.save=F12"; empty: no key), as Program options > Keyboard shortcuts gives them (core/keymap.inc)
            const std::string v = next();
            const size_t eq = v.find('=');
            if (eq != std::string::npos) gKeyBindArgs.push_back({v.substr(0, eq), v.substr(eq + 1)});
        }
        else if (a == "--release") sdlSetReleaseFixture(next());  // GitHub's answer for the newest release in a file, in place of GitHub's (sdl_updates.inc)
        else if (a == "--key") inputArgs.emplace_back('k', next());  // a key (Ctrl+A, 5, Ctrl+2: Ctrl is Cmd on macOS) pressed in the window, for a snapshot
        else if (a == "--click") inputArgs.emplace_back('c', next());  // x,y[:mods]: a left click there (window pixels; mods Shift+Ctrl+Alt; tile<k>: the middle of the Tiles list's k-th slot; custom=<name>: the Custom list's row of that name; pal=<name>: that item of a palette), for a snapshot
        else if (a == "--drag") inputArgs.emplace_back('d', next());  // x0,y0-x1,y1[:mods]: a left drag from the first point to the second, for a snapshot
        else if (a == "--lostdrag") inputArgs.emplace_back('l', next());  // x0,y0-x1,y1[:mods]: a left drag, then the window loses the focus before the release (Alt+Tab), for a snapshot
        else if (a == "--popclick") inputArgs.emplace_back('o', next());  // x,y: a left click there whose list or pop-out shows in the picture (sdl_popshot.inc), for a snapshot
        else if (a == "--move") inputArgs.emplace_back('m', next());  // x,y: the mouse moves there (no button), for a snapshot
        else if (a == "--type") inputArgs.emplace_back('t', next());  // text typed into the view with the focus (a search box, a number), for a snapshot
        else if (a == "--mapimage") gShotMapImages.push_back(next());  // the first options of the next Export map image dialog (sdl_map_image.inc), for a snapshot
        else if (a == "--pick") gShotPicks.push_back(next());  // a path, or cancel: the answer of the next file or folder dialog (none shows; the output says what it asked), for a snapshot
        else if (a == "--listpick") gShotListPicks.push_back(next());  // an item's label: the answer of the next list of the Classic triggers page (sdl_classic_triggers.inc pickOne), for a test
        else if (a == "--box") gShotBoxes.push_back(std::atoi(next().c_str()));  // n: the answer of the next message box, its button n from 0 (sdl_menus.inc: sdlShotBox), for a snapshot
        else if (a == "--ime") inputArgs.emplace_back('i', next());  // text[@caret]: an input method's composition (not committed; empty: it ends) in the view with the focus, for a snapshot
        else if (a == "--wheel") inputArgs.emplace_back('h', next());  // x,y,dx,dy[:precise][:mods][:Repeat<n>]: the wheel there (dy notches away from the user), or a trackpad's scroll (precise), for a snapshot
        else if (a == "--pinch") inputArgs.emplace_back('p', next());  // x,y,scale[:Alt]: a trackpad's pinch there (scale more than 1: the fingers move apart; Alt: the brush's size), for a snapshot
        else if (a == "--smartzoom") inputArgs.emplace_back('z', next());  // x,y: a trackpad's smart zoom (macOS: a double tap with two fingers) there, for a snapshot
        else if (a == "--swipe") inputArgs.emplace_back('g', next());  // x,y,left|right: a swipe of three fingers there (macOS's Swipe between pages), for a snapshot
        else if (a == "--wait") inputArgs.emplace_back('w', next());  // ms: the time passes for the program's timers (in order with the inputs), for a snapshot
        else if (a == "--driver") driverArg = next();  // the GPU driver tried first (direct3d12, vulkan, warp), for a test: memory per driver
        else if (a == "--script") { if (!sdlReadScript(next(), inputArgs)) return 1; }  // file[:times]: inputs from a file, times over (sdl_soak.inc), for a snapshot
        else if (a == "--rclick") rclickArgs.push_back(next());  // x,y[:n]: a right click there; the menu's items go to the output, item n runs, for a snapshot
        else if (!a.empty() && a[0] != '-') mapArg = a;
    }
    // An invite link from the system (stardraft://): the link only. The other arguments may be the link's own text
    // (a launcher that did not quote it), so none of them is an option.
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]).rfind("stardraft:", 0) == 0) {
            const std::string link = argv[i];
            if (!snapshot.empty()) break;  // (a test run: its options stay)
            for (int k = 1; k < argc; ++k)
                if (k != i) std::fprintf(stderr, "stardraft: an invite link is given: the argument %d is ignored\n", k);
            if (argc > 2) return 2;  // (an invite link comes alone: anything more is not from the link handler)
            mapArg = link;
            break;
        }
    if (!snapshot.empty()) gSilent = true, gNoBoxes = true, gShotDialogs = true, gTimelineByWait = true;  // (a snapshot shows no file dialog: --pick answers)
    if (!snapshot.empty()) draw::View::painted = kitpaint::dropdownWheelCheck;  // (the wheel steps every dropdown that shows: SHL-142)
    if (!gShotBoxes.empty()) msgbox::hostBox() = sdlShotBox;
    if (gNoBoxes || gNoActivate || gKpi) gMapMotion = false;  // (a snapshot or a test: the zoom is at its goal at once)
    if (gNoActivate) gSilent = true, gNoBoxes = true;  // (a test: no sound, the default settings, no question waits)
    // A test run (a snapshot, --silent) asks nothing, sends nothing and leaves the user's file types; with no settings file
    // of its own (--settings) it has the default settings: set before anything reads them (core/prefs.inc).
    if (devArg && !features10()) return std::printf("features of 1.0: not in this build\n"), 0;  // (tools/sdl_snapshots.py skips the case)
    if (!immersiveMode()) gState.funMode = false;  // (--immersive)
    const bool testRun = gSilent;
    gSettingsOff = gSilent && !settingsArg;
    // Windows: a crash's sender ends here, the crash handler goes in, and a map for the open program goes to it.
    if (const int sent = sdlWindowsFirst(argc, argv, testRun); sent >= 0) return sent;
    if (restartPid) restartWaitFor(restartPid);  // (before the pipe: the old program still listens; core/documents.inc)
    // (an update's old program file goes once the graphics device is made, below: until then it can go back)
    // (--noactivate: the test pipe, shell_sdl_win.inc's pipeName; a snapshot never sends or listens)
    if (!gMcpSession.empty() && !mcpSessionCheck()) return 1;  // (a managed editor: its session folder and key, sdl_mcp.inc)
    if (gMcpSession.empty() && sdlSendToOpenProgram(mapArg, testRun && !gNoActivate)) return 0;
    if (gNoActivate) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
#if defined(STARDRAFT_XDG)
    // The Wayland app id and X11's WM_CLASS: the .desktop file's name, so that the dock and the task bar show the
    // program's icon and name (packaging/linux), and SDL's launcher progress finds its .desktop file.
    SDL_SetAppMetadata("StarDraft 2", stardraft::buildVersion(), stardraft::xdg::kAppId);
    SDL_SetHint(SDL_HINT_APP_ID, stardraft::xdg::kAppId);
#endif
    // A second press is a double click only within 4 points of the first (SDL's default is 32, for touch screens: two
    // quick clicks on two rows of a list or two units of the map were a double click), as the desktop systems' own
    // distance (Windows: SM_CXDOUBLECLK, 4 pixels).
    SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, "4");
    // The click that activates a window (a floating palette, the main window) also acts in it: one click picks a
    // palette's item (macOS used it only to activate the window).
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
#ifdef __APPLE__
    SDL_SetHint(SDL_HINT_MAC_SCROLL_MOMENTUM, "1");  // a trackpad's scroll goes on after the fingers lift (its momentum), as in macOS's own programs
#endif
    startLap("arguments");
    if (!SDL_Init(SDL_INIT_VIDEO)) return std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()), 1;
    startLap("SDL_Init");
#ifdef __APPLE__
    // A map that the user opens from Spotlight while StarDraft is not running comes during the launch: the handler goes
    // on SDL's application delegate now (SDL_Init made it), before the first events. (The work waits for the window:
    // shellPost; not while a dialog or a sheet waits, as the Dock's and Finder's files: sdlUiWaits.)
    if (snapshot.empty()) macHandleSpotlightOpens([](const std::string& path) { shellPost([path] { if (!sdlUiWaits()) dropFile(path); }); });
#endif

    // The game data opens while the graphics device is made (the driver takes most of the start): it needs no device.
    // The settings are read once first, so the two threads only read them.
    std::string dataErr;
    std::wstring settingsRead;
    prefs::text(L"StarCraftFolder", settingsRead);
    std::future<bool> dataOpening = std::async(std::launch::async, [&] { return !noInstallArg && openInstall(installArg, dataErr); });

    // The device first (the renderer makes it with its shader formats), then the host on it.
    render::Renderer renderer;
    std::string err;
    if (gFailDeviceArg) err = "a test: no graphics device";  // (--fail-device: as a computer without Direct3D 12 or Vulkan)
    gpustart::before(renderer);
#ifdef _WIN32
    {  // (Program options > Graphics: the driver tried first)
        int pick = 0;
        prefs::number(L"GraphicsDriver", pick, 0, 3);
        static const char* const drivers[] = {"", "direct3d12", "warp", "vulkan"};
        renderer.setPreferredDriver(drivers[pick]);
    }
#endif
    if (!driverArg.empty()) renderer.setPreferredDriver(driverArg);
    if (gFailDeviceArg || !renderer.createDevice(err)) {
        // The window cannot show: a message box says why (the program has no console). After an update, the program
        // before it goes back in its place and starts (core/releases.inc: rollBackUpdate).
        std::fprintf(stderr, "%s\n", err.c_str());
        gpustart::ended();  // (no driver stopped the computer: the box says why)
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i)
            if (std::string(argv[i]) != "--fail-device") args.push_back(argv[i]);
        std::wstring said = releases::rollBackUpdate(stardraft::platform::programFile(), args, err);
#if defined(_WIN32)
        const wchar_t* needs = L"Direct3D 12 or Vulkan";
#elif defined(__APPLE__)
        const wchar_t* needs = L"Metal";
#else
        const wchar_t* needs = L"Vulkan";
#endif
        if (said.empty()) said = tr(L"Could not start: the video card is not usable (") + trMessage(err) + L"). " + needs + tr(L" is necessary.");
        std::printf("graphics: %s\n", narrow(said).c_str());
        if (!gNoBoxes) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "StarDraft 2", narrow(said).c_str(), nullptr);
        return 1;
    }
    startLap("graphics device");
    gpustart::made(renderer);
    sdlRemoveOldProgram();  // (an update's old program file: the new program works here; sdl_updates.inc)
    SDL_GPUDevice* device = renderer.device();
    gRenderer = &renderer;
    gDevice = device;

    float scale = scaleArg > 0 ? scaleArg : SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (scale <= 0) scale = 1;
    const char* basePath = SDL_GetBasePath();
    std::string base = basePath ? basePath : "";
#if defined(STARDRAFT_XDG)
    {  // (the files beside the program, as a build has them; an installed program has them in ../share/stardraft)
        std::error_code ec;
        const fs::path shared = fs::path(base) / ".." / "share" / "stardraft";
        if (!fs::exists(fs::path(base) / "res", ec) && fs::exists(shared / "res", ec)) base = (shared.lexically_normal() / "").string();
    }
#endif
    int status = 0;
    {
        // Order matters: the host (which makes the ImGui context the fonts go into) outlives the root view.
        kit_sdl::SdlHost host(device);
        gHost = &host, gProgramFolder = base;
        if (gSilent) host.privateClipboard = &gClipboardArg;  // (a test or a demo: text fields and Copy share the test's clipboard)
        host.setScale(scaleArg);  // (0: the display's scale; the views lay out at it)
        host.setNoActivate(gNoActivate);
        host.setSnapshotKeysFromOpener(gKeysFromOpener);
        host.setWindowMadeHook(sdlTitleBarOfNewWindow);  // (Windows: each window's title bar in the theme)
        kit_sdl::setEmbeddedFiles(sdlEmbeddedFiles());  // (Windows: the atlases, the icon and the Noto Sans fallback are in StarDraft 2.exe too)
        kit_sdl::setUiFontHeight(sdlUiFontHeight());  // (Windows: the system's message font size)
        startLap("host");
        std::printf("stardraft_editor: fonts %s, scale %.2f\n", kit_sdl::loadFonts(base + "fonts/").c_str(), double(scale));
        // The text sizes at this scale (the snapshots check that the small text grows with the UI's: the rail's labels)
        std::printf("stardraft_editor: text %d px, small text %d px, titles %d px\n", kit::px(15), kit::px(draw::kMinTextPx),
                    -(shellUiFontLfHeight() * 3 / 2));
        startLap("fonts");
        if (!kit_sdl::loadIconAtlases(device, base + "res/")) std::printf("stardraft_editor: no icon atlases in res/\n");
        startLap("icons");
        // The atlas cells of the icons at this scale (the snapshots check them: at scale 2 a 16 px icon is 32 px from the
        // 32 px atlas, and the Start page's 32 px card icon 64 px from the 64 px atlas, sharp on a Retina display).
        std::printf("stardraft_editor: icons %d px from the %d px atlas, card icons %d px from the %d px atlas\n", kit::px(16),
                    kit_sdl::iconAtlasCell(0, kit::px(16)), kit::px(32), kit_sdl::iconAtlasCell(0, kit::px(32)));
        if (!kit_sdl::loadResourceIcon(1, base + "res/stardraft.ico")) std::printf("stardraft_editor: no app icon in res/\n");  // (About's)
        host.setHoverHook(sdlHover);  // the views' tooltips (sdl_tips.inc)
        host.setKeyFilter(sequenceKey);  // the second key of a two-key shortcut (Ctrl+K, G: sdl_menus.inc)
        host.setModifierHook([] {  // the modifier key's mark at the mouse (core/map_mod_mark.inc), with no move of the mouse
            if (gRoot && gState.mouseIn) ++gRoot->map.modRepaints, gRoot->map.invalidate();
            if (gRoot && gState.keyHints) gRoot->status.invalidate();  // (the held key's hint is bright: core/tool_hints.inc)
            terrainMapperModifiers();  // (Rectangle match: the Ctrl+click block's shape in Mod tiles)
        });
        kit::TextField::setMenuHook(sdlTextFieldMenu);  // (Report feedback in a text field's menu)
        host.setRightTakenHook(sdlRightClickTaken);
        host.setRightClickHook(sdlWindowRightClick);  // Report feedback in the dialogs and pop-outs (sdl_menus.inc)
#ifdef __APPLE__
        if (snapshot.empty()) {  // a trackpad's scroll moves the map, a wheel zooms it: macOS tells them apart (mac_input.mm)
            macWatchScrolls();
            host.setPreciseScrollHook(macLastScrollPrecise);
            // A scroll's fingers and its momentum stay on the view it began on; the smart zoom and the swipes go to the
            // window under the mouse (mac_input.mm).
            host.setScrollContinuesHook(macScrollContinues);
            macWatchGestures([] { kit_sdl::SdlHost::pushGesture(draw::MouseKind::SmartZoom, 0); },
                             [](int dir) { kit_sdl::SdlHost::pushGesture(draw::MouseKind::Swipe, dir); });
        }
#endif

        // The game data (the map needs it), then the map from the command line.
        startLap("hooks");
        const bool dataOpened = dataOpening.get();
        startLap("game data (the rest)");
        if (dataOpened) gDataOk = true;
        else {
            gDataError = "No StarCraft install found: select the StarCraft folder, or start with --install <folder>, or STARDRAFT_INSTALL";
            if (!dataErr.empty()) gDataError += ". Game data: " + dataErr;
            // The start page's banner asks for the folder (Browse); under the notice, the game data's own reason when
            // a folder was there but its data did not open (a damaged install).
            gStartView.installMissing = true;
            gStartView.dataError = trMessage(dataErr);
        }
        gStartView.onBrowseInstall = [] { shellPost(browseInstallFolder); };  // (after the click: the dialog waits for its answer)
        gStartView.onLoadMod = [] { shellPost(browseModFolder); };
        if (pickInstallArg == "found") {  // (a snapshot: the folder that the search finds, as if the user picked it)
            std::string ignored;
            pickInstallArg = openInstall(installArg, ignored) ? narrow(gInstallInUse.wstring()) : std::string();
        }
        if (!pickInstallArg.empty()) installFolderPicked(pickInstallArg);  // (a snapshot: the folder as Browse's dialog gives it)
        if (!pickModArg.empty()) modInstallPicked(pickModArg);
        // The dock layout (core/dock_prefs.inc), the recent lists, the working folder and the unit limits in the
        // settings, as the Win32 program at its start (snapshots: the defaults).
        // (--settings: a snapshot reads the file's, and still saves nothing)
        if (!gSilent || settingsArg) loadDock(), loadRecentLists(), loadUnitLimits(), loadKnownChoices(!gSilent && gMcpSession.empty());
        gSettingsOff = gSilent && !settingsArg;
        if (loadSettingsTable()) shellRendererGraphics(gState.quality, gState.carbot);  // the menus' options (core/app_settings.inc)
        keymapLoad();  // the keys that the user changed (core/keymap.inc; a test: the defaults and --bind's)
        cmbwKeepSd();  // (Cosmonarchy and 1.16.1's MPQs: SD art only)
        cmbwUseFolderSetting(), cmbwUseTerrainOverrideSetting(), cmbwUsePassagesSetting();
        stardraft::rampRefitOn() = kRampTools;  // (the ramps in every build: a terrain edit fits them again)
        if (!passagesArg.empty()) {  // (--passages: as Program options' Ramp and bridge mappings with that file)
            stardraft::passages::Passages p;
            std::string err;
            if (stardraft::passages::load(fs::u8path(passagesArg), p, err)) {
                stardraft::passages::use(p), PassagesView::inUseFile() = fs::u8path(passagesArg), PassagesView::inUseOn() = true;
                std::printf("passages: %zu ramps, %zu bridges\n", p.ramps.size(), p.bridges.size());
            }
            else std::printf("passages: %s\n", err.c_str());
        }  // (Program options' Cosmonarchy folder: core/cmbw.inc)
        gSettingsOff = gSilent;  // (snapshots and tests: the defaults, and nothing saved)
        // (an editor that an agent drives, --mcp-session: the user's settings, read; nothing saved, no recent list or
        // last session of its own: sdl_mcp.inc)
        if (!gMcpSession.empty()) gSettingsOff = true, prefs::store().setReadOnly(true);
        gMapPrefsOn = (!gSilent || settingsArg) && gMcpSession.empty();  // (the maps' own files: a snapshot's next to its --settings file, core/map_prefs.inc; a managed editor writes none)
        // A settings file that is not JSON (a hand edit): the Log says so; its first save keeps a copy of it.
        if (const std::string& bad = prefs::store().readError(); !bad.empty()) shellLogError(widen(bad));
        cleanUnsavedProjects();  // the unsaved projects' folders of programs that ended (core/documents.inc; not in a test run)
        loadLanguageSdl(langArg);  // the language (sdl_options.inc): the canvas translates with it from the first frame
        loadThemeSdl(themeArg, accentArg);  // the theme and the accent in the settings
        if (previewArg) gDock.scriptPreview = true;
        if (trigCodeArg) gDock.triggerCode = true;
        registerMapCommands();  // the Map workspace's command table (core/map_commands.inc): the menus and keys read it
        registerWorkspaceView(Workspace::Files, gFilesFrame);  // the Assets / Files workspace (sdl_files.inc), with its scroll bar
        sdlElementsInit();
        registerWorkspaceView(Workspace::Elements, gSdlElements);  // the Elements workspace (sdl_triggers.inc)
        registerMapPages();  // the map pages' workspaces (sdl_map_pages.inc)
        registerWorkspaceView(Workspace::Briefing, gSdlBriefing);  // the Briefing workspace (sdl_briefing.inc)
        registerWorkspaceView(Workspace::Data, gSdlData);  // the Data workspace (sdl_data.inc)
        registerWorkspaceView(Workspace::Project, gSdlProject);  // the Project workspace (sdl_project.inc)
        registerWorkspaceView(kModPage, gSdlModPage);  // a game mod's Mod page (core/views_mod_page.inc)
        registerWorkspaceView(kModFiles, gSdlModFiles);  // and its Files page (core/views_mod_files.inc)
        registerWorkspaceView(kModCampaign, gSdlModCampaign);  // and its Campaign page (core/views_mod_campaign.inc)
        registerWorkspaceView(Workspace::Screens, gSdlModScreens);  // and its Screens page (core/views_mod_screens.inc)
        registerWorkspaceView(Workspace::Triggers, gSdlTriggers);  // the Triggers workspace (sdl_triggers.inc)
        registerWorkspaceView(Workspace::AiScripts, gSdlAiScripts);  // the AI scripts workspace (sdl_ai_scripts.inc)
        registerWorkspaceView(Workspace::Help, gHelpWsView);  // the Help workspace (sdl_help.inc)
        initStartPage();  // the start page's callbacks (sdl_start.inc)
        MainView root;
        gRoot = &root;
        // The menus show the shortcuts as this system does (macOS: the Mac symbols). macOS: the menu bar is the
        // system's (in a snapshot only for --check menus) and so are the context menus (a run with a window).
        kit::Menu::setShortcutText([](const std::wstring& s) { return shortcutText(s); });
        if (snapshot.empty() || hasCheck("menus")) sdlUseNativeMenus(snapshot.empty());
        gCaretCheck = hasCheck("caret");  // (the focus lines of the inputs: sdl_menus.inc)
        rebuildMenus();
        host.setQuitRequest(requestQuit);  // the window's close and the system's quit ask about unsaved changes first
        // Files dropped on the window, and on macOS the maps that Finder opens with StarDraft: as the Windows program's
        // drop (core/documents.inc), after the save question for the open map (SDL has one tab).
        host.setDropHook([](const std::string& path, SDL_WindowID window) {
            shellPost([path, window, mod = openModHere()] {
                if (!sdlUiWaits() && !sdlModStoryDrop(path)) dropFile(path, mod);
            });
        });
        macDockSetup(sdlDockItems, sdlDockOpen);  // macOS: the Dock icon's menu of recent maps and projects (sdl_dock.inc)
        host.setBeforePump([] {
            runPosted();  // the posted work runs outside the frame hook (a dialog it opens pumps frames)
            sdlDockWatchBuild();  // (macOS: Build's bar and badge on the Dock icon)
            sdlXdgFrame();  // (Linux: the recently used files, Build's notification and progress: sdl_xdg.inc)
            sdlUpdateAskFrame();  // (the question about a newer release, at the start and after a time away: sdl_updates.inc)
            sdlWinTestPump();  // (--frames, --wintest: sdl_window_test.inc)
            gpustart::shown(gHost ? gHost->presentedFrames() : 0);  // (the driver showed the window)
            sdlFloatPaletteFrame();  // (the floating palette's place as the user moves it: sdl_palette_float.inc)
            sdlTerrainMapperFrame();  // (the Mod terrain mapper's)
            sdlAreaMeasureFrame();  // (the Measure card shows with a Measure tool: sdl_area_measure.inc)
            sdlPassagesFrame();   // (the Ramp and bridge mapper's window place)
            sdlRecolorFrame();    // (the Recolor preview's window place)
            sdlPalettePanelsFrame();  // (the palette panels of the active tab show, and their places: sdl_palette_panels.inc)
            mapLayersFrame();  // (the map's layers: core/map_layers.inc)
            sdlFollowSystemLook();  // (macOS, Linux: the system's look changed; also while no frame comes: sdl_window.inc)
        });
        host.setFrameHook([](SDL_GPUCommandBuffer* cmd) {
            gSdlDataMoving = false;  // (this frame's paint says it again: sdl_data.inc)
            drawMapOfRoot(cmd);
            sdlWindowFrame();  // (the title bar's file and edited dot, the system's look: sdl_window.inc)
        });
        // A snapshot with input: the root is in the host's window for the snapshot from the start (SdlHost::snapshotInput),
        // as a window's views are: what opens before the first frame (a page's timer that reads the map again after an
        // undo) has the host, and the focus stays from one input to the next.
        if (!snapshot.empty() && !inputArgs.empty()) host.snapshotInput(root, width, height, {});
        if (!snapshot.empty()) sdlFloatPaletteSetup();  // (a snapshot with input: the floating palette's window shows over the root)
        if (cmbwArg && mapArg.empty()) newCmbwMap();  // (with a map: it opens as a Cosmonarchy map, if it is one)
        if (!mapModArg.empty()) {
            stardraft::GameMod mod;
            std::string err;
            if (mod.open(widen(mapModArg), err)) gModOpenAs = mod.folder();
            else std::printf("map mod: %s (WRONG)\n", err.c_str());
        }
        const bool withMod = gModOpenAs.has_value();
        if (!mapArg.empty()) openAny(widen(mapArg));  // a map, or a project (.eds, .stardraft, its folder): as File > Open does
        if (withMod) {
            const auto light = modLightNow();
            std::printf("map mod: %s; unit 0 \"%s\"; light %.2f,%.2f,%.2f\n", tabMod().empty() ? gameMods() ? "none (WRONG)" : "none" : narrow(modFolderName(tabMod())).c_str(),
                        gState.ed && gState.ed->unitTypes().size() ? gState.ed->unitTypes()[0].name.c_str() : "", light[0], light[1], light[2]);
        }
        bool openLast = false;  // Program options > Open the last project on start (as the Win32 program)
        if (restartPid) restartReopen();  // what the old program had open (the setting Reopen: core/documents.inc)
        else if (mapArg.empty() && dropArg.empty() && !gSilent && gMcpSession.empty() && sdlSessionReopen()) {
            // (Program options > Open last session's tabs on start: they are open)
        } else if (mapArg.empty() && dropArg.empty() && !gSilent && gMcpSession.empty() && prefs::flag(L"OpenLastProject", openLast) && openLast && !gRecentProjects.empty()) {
            std::error_code ec;
            if (fs::exists(gRecentProjects.front(), ec)) openAny(gRecentProjects.front());
        }
        if (untitledArg) newUntitledProject();
        if (!gameModArg.empty()) {
            const bool was = std::exchange(gSelfTest, true);  // (the user's recent lists stay as they are)
            const fs::path folder = widen(gameModArg);
            stardraft::GameMod mod;
            std::string err;
            if (gameModArg.ends_with("-2") && (!stardraft::GameMod::create(widen(gameModArg.substr(0, gameModArg.size() - 2) + "-1"), mod, err))) std::printf("mod: %s (WRONG)\n", err.c_str());
            else if (gameModArg.ends_with("-2")) openAny(mod.folder());  // (<folder>-2: a mod <folder>-1 in a tab before it)
            if (stardraft::GameMod::isMod(folder) || stardraft::GameMod::create(folder, mod, err)) openAny(folder);
            gSelfTest = was;
            std::printf("mod: %s %s\n", activeGameMod() ? "open (yes)" : gameMods() ? "not open (WRONG)" : "not open", err.c_str());
        }
        if (!newProjectArg.empty()) {  // (as the Windows datashot project:)
            std::string err;
            const bool was = std::exchange(gSelfTest, true);  // (the user's recent lists stay as they are)
            const bool made = gDataOk && createProject(fs::path(widen(newProjectArg)), "Sample", false, err, {});
            gSelfTest = was;
            std::printf("new project: %s %s\n", made && activeProject() ? "made (yes)" : "not made (WRONG)", err.c_str());
        }
        if (!newProjectMapArg.empty()) {
            std::string err;
            const bool was = std::exchange(gSelfTest, true);  // (the user's recent lists stay as they are)
            const bool made = gDataOk && createProject(fs::path(widen(newProjectMapArg)), "Sample", true, err, {}, 1);
            gSelfTest = was;
            std::printf("new project from the map: %s %s\n", made && activeProject() ? "made (yes)" : "not made (WRONG)", err.c_str());
        }
        if (!importArg.empty()) {  // the wizard's steps with the recommended choices, then Import
            const size_t bar = importArg.find('|');
            ImportWizardView v(fs::path(widen(importArg.substr(bar + 1))).wstring());
            const bool was = std::exchange(gSelfTest, true);
            const bool read = gDataOk && bar != std::string::npos && v.setFile(fs::path(widen(importArg.substr(0, bar))));
            for (int k = 0; read && k < 4; ++k) v.stepped(kImportNext);
            const bool made = read && v.step() == 3 && importFromWizard(v);
            gSelfTest = was;
            std::printf("import: %s, %s\n", made && activeProject() ? "the project is made and open (yes)" : "no project (WRONG)", narrow(gState.message).c_str());
        }
        for (int m = 0; !modeArg.empty() && m < kModeCount; ++m) {
            std::string name = narrow(kModeNames[m]);
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            if (name == modeArg) setMode(Mode(m));
        }
        // A workspace by name (the order of the Workspace enum): its view shows, or "Not on this system yet" where none is.
        if (!workspaceArg.empty()) sdlWorkspaceByName(workspaceArg);  // (sdl_soak.inc: kWorkspaceNames)
        else if (activeGameMod() && !dataArg.empty()) setWorkspace(Workspace::Data);  // (a mod opens on its Campaign page)
        if (!aiArg.empty()) sdlAiScriptsDemo(aiArg);  // (sdl_ai_scripts.inc)
        if (!dropArg.empty() && !dataArg.empty()) sdlDataSelect(dataArg);  // (a mod's Wireframes tab takes a picture)
        if (!dropArg.empty()) {  // (after the workspace: in the Assets workspace a sound imports)
            dropFile(dropArg);
            sdlFlushAssetDrops();
            std::printf("drop: %s\n", narrow(gState.message).c_str());
        }
        if (rectArg) setMode(Mode::Terrain), setTerrainRect(true);
        if (customArg) setMode(Mode::Terrain), setTerrainKind(2);
        if (solidArg) setMode(Mode::Terrain), setTerrainKind(3);
        if (!palViewArg.empty()) sdlPaletteViewShot(palViewArg);  // (not saved: a snapshot saves no settings)
        if (previewArg && !gProj.sections.empty()) triggersRefresh(gProj.sections.back());  // the last script in the preview (as scriptpreview:)
        if (!dataArg.empty()) sdlDataSelect(dataArg);
        if (!ctArg.empty()) sdlClassicTrigSelect(ctArg);
        if (!trigArg.empty() || !trigSelArg.empty()) sdlTrigSelect(trigArg, trigSelArg);
        if (trigCodeArg) trigCodeRefresh(true), std::printf("trigger code: %s\n", gSdlTrigCode.markedText().c_str());
        if (!briefArg.empty()) sdlBriefingSelect(briefArg);
        if (newPageArg == "classic" || newPageArg == "eud" || newPageArg == "cosmonarchy" || newPageArg == "mod") openNewPageSdl(newPageArg == "mod" ? 3 : newPageArg == "eud" ? 1 : newPageArg == "cosmonarchy" ? 2 : 0);
        if (newPageArg == "generate") openNewPageGenerateSdl();
        if (buildArg) snapshot.empty() ? command(ID_PROJ_COMPILE) : sdlBuildShot();  // (a snapshot: until the build ends, sdl_build.inc)
        if (!gameStopArg.empty()) sdlGameStopShot(gameStopArg);
        if (logArg) gLogPane.setExpanded(true);
        if (!gDataOk) setMessage(trMessage(gDataError));
        std::printf("stardraft_editor: GPU %s, %s\n", renderer.driver(), gDataOk ? "game data" : gDataError.c_str());
        // (a report's Log says which driver and video card; not on the Log's bar: Program options shows it)
        if (!gDemoRun) sdlLogQuiet(tr(L"Graphics: ") + sdlGraphicsInUse());
        // --check: one list for all the checks. Each part of the program takes its own values (false: not its value);
        // a value that no part takes is WRONG. (A new check: one more "||" here, not one more --check option.) The
        // window's, the menu bar's and the Dock's lines come after the snapshot (hasCheck).
        sdlApplyReleaseFixture();  // (--release: the top bar's Update)
        for (const std::string& c : checkArgs) {
            std::string out;
            if(areaMeasureControlsCheck(c,out)){std::printf("%s",out.c_str());continue;}
            if (editedGraphicsCheck(c, out) || outlinesCheck(c, out)) { std::printf("%s", out.c_str()); continue; }  // (core/map_scene.inc)
            const bool afterSnapshot = c == "window" || c == "menus" || c == "dock" || c == "dragkeys" || c == "pasteobjects" || c == "names" || c == "caret" || c == "dataform" || c == "datatable" || c == "resize" || c == "screenshot" || c == "windowpicture" || c == "recolor" || c == "devfeatures" || c == "maphistory" || c == "timeline" || c == "timelineway" || c == "players" || c == "est" || c == "classicrows" || c == "unitsearch" || c == "classictext" || c == "protect" || c == "dynamic" || c == "clipboard" || c == "ui" || c == "mapsettings" || c == "overlaynames" || c == "trignames" || c == "hiddenlocs" || c == "noteimages" || c.rfind("filewatch:", 0) == 0 || c.rfind("trigfile:", 0) == 0 || c.rfind("agentsetup:", 0) == 0 || c == "trigblocks" || c == "codepane" || c == "triggerslocked" || c == "keymap" || c == "shortcuts" || c.rfind("drawfuncs:", 0) == 0;
            if(symmetryCopiesCheck(c,out)||symmetryOptionsCheck(c,out)||symmetrySourceProfilesCheck(c,out)){std::printf("%s",out.c_str());continue;}
            if (!(scmscxStartCheck(c, out) || sdlDistCheck(c, out) || sdlXdgCheck(c, out) || sdlFloatPaletteCheck(c, out) || sdlUpdateCheck(c, out) || sdlDataCheck(c, out) || sdlHelpCheck(c, out) || creepCheck(c, out) || afterSnapshot)) out = "check: no check \"" + c + "\" (WRONG)\n";
            {std::string mirrored;if(mirroredCopyCheck(c,mirrored))out=std::move(mirrored);}
            {std::string remix;if(remixCheck(c,remix)||remixShotCheck(c,remix))out=std::move(remix);}  // (core/remix_tool.inc)
            std::printf("%s", out.c_str());
        }

        if (!snapshot.empty()) {
            // A map's dialog (--dialog unitprops|locprops|prompt|quick, sdl_map_dialogs.inc) is the picture at its own size.
            MapDialogShot mapShot;
            if (mapDialogShot(dialogArg, mapShot)) width = mapShot.size.x, height = mapShot.size.y;
            // valuepop: the value pop-out (core/views_value_pop.inc) at its own size: a text with values (valuepop), a
            // number (valuepop:number), a text the game shows with its colors (valuepop:colors) or a plain text (valuepop:text).
            std::unique_ptr<ValuePopView> valueShot;
            if (dialogArg.rfind("valuepop", 0) == 0) {
                ValuePopSpec spec;
                const std::string kind = dialogArg.size() > 9 ? dialogArg.substr(9) : "";
                if (kind == "number") {
                    spec.type = "Number", spec.title = L"Amount   0\x2013" L"100", spec.min = 0, spec.max = 100, spec.initial = "25", spec.inRepeat = true;
                } else if (kind == "colors") {
                    spec.type = "Text", spec.colorsOnly = spec.lobbyColors = true, spec.title = L"Mission objectives";
                    spec.initial = "\x13\x04" "Destroy\x01 the \x06" "enemy base\x01.\nKeep {your} hero alive.";
                } else if (kind == "text") {
                    spec.type = "Text", spec.title = L"Output file", spec.initial = "build/bneck.scx";
                } else if (kind == "code" || kind == "code:put") {  // epScript, the caret in a sound's name (code:put: the first sound put in)
                    spec.type = "Code", spec.code = true, spec.title = L"epScript";
                    spec.initial = "// Warn all players\nPlayWAV(\"misc\\\\b\");";
                } else if (kind == "sound") {  // a sound's path, typed
                    spec.type = "Sound", spec.title = L"Sound file", spec.initial = "buzz";
                } else {
                    spec.type = "Text", spec.insertValues = true, spec.title = L"Text";
                    spec.initial = "\x03Welcome\x01, {name(current player):s}! You have {gold} minerals{{!}}\n\x13{P2:c}Blue team: {kills:x}";
                }
                valueShot = std::make_unique<ValuePopView>(spec);
                if (spec.code) {
                    ValuePopField& f = valueShot->field();
                    f.model().setCaret(f.text().find(L"\")"));
                    f.afterInput();
                    const auto& rows = valueShot->suggestions();
                    for (size_t i = 0; kind == "code:put" && i < rows.size(); ++i)
                        if (rows[i].kind == ValueSuggestion::Kind::Item) {
                            valueShot->putIn(int(i));
                            break;
                        }
                    for (const auto& r : valueShot->suggestions()) std::printf("sound row: %s\n", narrow(r.name + r.about).c_str());
                    std::printf("code: %s\n", narrow(f.text()).c_str());
                }
                const draw::Point sz = valueShot->outerSize();
                width = sz.x, height = sz.y;
            }
            // The picture is the window's root, or the dialog's view (--dialog options|feedback|listpick) at the --size given.
            // --dialog about, message and tip take their own sizes: About's, the message box's for the Windows
            // program's msgbox: text, and the tooltip's for its text.
            FeedbackView feedbackShot(gFeedbackProgram, L"Color (Player 1)");
            feedbackShot.place = L"the Players page > Players";
            // screenshot: Report feedback's screenshot dialog on a test picture (a grid of colored squares, 640 x 400);
            // feedback:shot: the feedback dialog with that picture attached.
            FeedbackPicture testPicture;
            testPicture.w = 640, testPicture.h = 400, testPicture.rgba.resize(size_t(640) * 400 * 4);
            for (int y = 0; y < 400; ++y)
                for (int x = 0; x < 640; ++x) {
                    uint8_t* p = &testPicture.rgba[(size_t(y) * 640 + size_t(x)) * 4];
                    const bool dark = ((x / 40) + (y / 40)) % 2 == 0;
                    p[0] = uint8_t(dark ? 40 : 70 + x / 8), p[1] = uint8_t(dark ? 60 : 90 + y / 8), p[2] = uint8_t(dark ? 90 : 140), p[3] = 255;
                }
            if (dialogArg == "feedback:shot") feedbackShot.setScreenshot(testPicture);
            ScreenshotPaintView paintShot(testPicture);
            ScreenshotDialog paintDlg;
            if (dialogArg == "screenshot") {
                const draw::Point sz = screenshotDialogSetup(paintDlg, paintShot, ::scale(1200), ::scale(800));
                width = sz.x, height = sz.y;
                gShotPaint = &paintShot;
            }
            NewProjectStart projectStart;  // (newproject: File > Project > New EUD map's fields, as sdl_project.inc fills them)
            projectStart.name = gState.ed && !gState.ed->path().empty() ? gState.ed->path().stem().wstring() : L"MyMap";
            projectStart.location = defaultProjectsFolder().make_preferred().wstring();
            if (docOpen()) projectStart.openMap = docTitle(gActive, false);
            NewProjectView projectShot(projectStart);
            TextPromptView promptShot(L"0x", false);
            std::vector<NumberAsk> numberAsks{{L"Width", L"pixels", 64, 1, 8192}, {L"Height", L"pixels", 32, 1, 8192}, {L"X offset", L"pixels", 0, 0, 8191}, {L"Y offset", L"pixels", 0, 0, 8191}};
            NumberPromptView numbersShot(numberAsks);  // numbers: the number form (View > Grid > Custom; --size 385x205)
            // listpick: the list picker as a multi-pick of unit types (classictrig:values on Windows; --size 378x494).
            std::vector<ListPickItem> pickItems;
            for (int u = 0; u <= 227; ++u) pickItems.push_back(ListPickItem{unitDisplayName(u), L"", std::to_string(u), "", -1});
            ListPickView pickShot(L"Search values", pickItems, "");
            // blockpick: Add an action's block picker (as the Windows picker's window; --size 1266x861 its client area at 100 %).
            BlockPickView blockShot(gSdlBlockPickHost, triggerPickSet(dialogArg == "blockpick:cond"), {}, {});  // (blockpick:cond: the conditions)
            BlockPickView stepShot(gSdlBlockPickHost, scriptsview::stepPickSet(), {}, {});  // (blockpick:step: the steps of an animation script)
            pickShot.setMulti({"0", "1", "37"}, L"Set");
            draw::View* shown = &root;
            if (dialogArg == "options" || dialogArg.rfind("options:", 0) == 0) {  // Program options at its first tab, or options:<tab>
                shown = &gOptionsView;
                gOptionsView.setTab(dialogArg == "options" ? 0 : std::atoi(dialogArg.c_str() + 8));
                gOptionsView.showTabStrip(true, kOptionsFooter);
            } else if (dialogArg == "feedback" || dialogArg == "feedback:shot") shown = &feedbackShot;
            else if (dialogArg == "screenshot") shown = &paintDlg;
            else if (dialogArg.rfind("terrainmapper", 0) == 0) {  // terrainmapper[:<era>[/<row>]]: the Mod terrain mapper on that tileset (--cmbw); its list printed
                shown = &gTerrainMapperView;
                gTerrainMapperView.setAsync(false);
                std::string name = dialogArg.size() > 14 ? dialogArg.substr(14) : std::string();  // (after "terrainmapper:")
                if (const size_t at = name.find('@'); at != std::string::npos) {  // (...@<file>: those rules)
                    gTerrainMapperView.useFile(std::filesystem::u8path(name.substr(at + 1)));
                    name.resize(at);
                }
                int era = -1;
                if (!name.empty() && std::isdigit(static_cast<unsigned char>(name[0]))) era = name[0] - '0', name = name.size() > 2 ? name.substr(2) : std::string();
                int newArch = 0;  // (<era>/+<archetype>: a new terrain of that archetype, as New terrain makes it)
                if (name.size() > 1 && name[0] == '+') newArch = std::atoi(name.c_str() + 1), name.clear();
                // (<era>/new[:<archetype>:<tileset>]: the New terrain page, that tileset's border of that archetype picked)
                int pageArch = -1, pageEra = -1;
                std::wstring matchName, matchLast;  // (<era>/match:<tileset>:<template terrain>:<tile>: a terrain of it, its first rect that tile pair, then Match by offset)
                int matchEra = -1, matchTile = 0;
                if (name.rfind("match:", 0) == 0) {
                    const size_t a = name.find(':', 6), b = a != std::string::npos ? name.rfind(':') : a;
                    if (a != std::string::npos && b > a)
                        matchEra = std::atoi(name.c_str() + 6), matchName = widen(name.substr(a + 1, b - a - 1)), matchTile = std::atoi(name.c_str() + b + 1),
                        matchLast = widen(name.substr(b + 1));
                    name.clear();
                }
                std::string newOn;  // (<era>/newon=<tileset>:<template terrain>:<its ground>:<border>: New terrain makes it; its canvas's tiles printed)
                if (name.rfind("newon=", 0) == 0) newOn = name.substr(6), name.clear();
                if (name.rfind("new", 0) == 0) {
                    pageArch = 0;
                    if (const size_t c = name.find(':', 4); name.size() > 4) pageArch = std::atoi(name.c_str() + 4), pageEra = c != std::string::npos ? std::atoi(name.c_str() + c + 1) : -1;
                    name.clear();
                }
                int dupStep = -1;  // (<name>!dup<step>: the Duplicate with offset wizard for it, at that step (0 to 2))
                if (const size_t d = name.find("!dup"); d != std::string::npos && name.compare(d, 7, "!dupon=") != 0 && d != std::string::npos) dupStep = std::atoi(name.c_str() + d + 4), name.resize(d);
                std::string dupOn;  // (<name>!dupon=<border>[=<offset>]: a copy of it on that border, its canvas's tiles printed)
                if (const size_t d = name.find("!dupon="); d != std::string::npos) dupOn = name.substr(d + 7), name.resize(d), dupStep = -1;
                bool repeatTest = false;  // (<name>!repeat: views_isom_rules.inc repeatTest)
                int repeatFrom = 100;
                bool repeatMixed = false;  // (...!repeat=<group>,mixed: each row repeats after another number of tiles)
                for (std::string* s : {&name, &newOn})  // (...!repeat=<group>: with the mod's tiles from that group on)
                    if (const size_t d = s->find("!repeat"); d != std::string::npos) {
                        if (d + 7 < s->size() && (*s)[d + 7] == '=') repeatFrom = std::atoi(s->c_str() + d + 8);
                        repeatTest = true, repeatMixed = s->find(",mixed", d) != std::string::npos, s->resize(d);
                    }
                std::string clicks;  // (<name>!clicks=<rect>:<group>.<subtile>,...: views_isom_rules_match.inc clicksTest)
                for (std::string* s : {&name, &newOn})
                    if (const size_t d = s->find("!clicks="); d != std::string::npos) clicks = s->substr(d + 8), s->resize(d);
                bool detailedTest = false;  // (<name>!detailed: views_isom_rules_match.inc detailedTest)
                if (const size_t d = name.find("!detailed"); d != std::string::npos) detailedTest = true, name.resize(d);
                bool fillTest = false;  // (<name>!fill: views_isom_rules_match.inc fillTest)
                if (const size_t d = name.find("!fill"); d != std::string::npos) fillTest = true, name.resize(d);
                if (const size_t d = name.find("!eyes"); d != std::string::npos)  // (<name>!eyes[=<row>]: the overlays' menu open, the mouse on that row)
                    gTerrainMapperView.showEyes(d + 6 < name.size() ? std::atoi(name.c_str() + d + 6) : -1), name.resize(d);
                gTerrainMapperView.showFirst(era, name);
                gTerrainMapperView.open();
                if (detailedTest) std::printf("%s\n", gTerrainMapperView.detailedTest().c_str());
                if (fillTest) std::printf("%s\n", gTerrainMapperView.fillTest(true).c_str());
                if (repeatTest && newOn.empty()) std::printf("%s\n", gTerrainMapperView.repeatTest(repeatFrom, repeatMixed).c_str());
                if (newArch && !gTerrainMapperView.newTerrainTest(newArch)) std::printf("no game border of archetype %d\n", newArch);
                if (matchEra >= 0 && matchName.rfind(L"ref=", 0) == 0) {  // (match:<tileset>:ref=<template>:<border>... as refcheck)
                    const std::wstring rest = matchName.substr(4);
                    int gridFrom = -1, gridTo = -1;
                    if (const size_t bar = matchLast.find(L'|'); bar != std::wstring::npos) {  // (...|rm: then Rectangle match; |grid:<from>:<to>: a grid match too)
                        const std::wstring opt = matchLast.substr(bar + 1);
                        matchLast.resize(bar);
                        gTerrainMapperView.setMatchModeTest(true);
                        if (opt.rfind(L"grid=", 0) == 0 && opt.find(L'-', 5) != std::wstring::npos)  // (|grid=<from>-<to>)
                            gridFrom = std::stoi(opt.substr(5)), gridTo = std::stoi(opt.substr(opt.find(L'-', 5) + 1));
                    }
                    if (gridFrom >= 0) {
                        std::printf("%s\n", gTerrainMapperView.refCheckOf(matchEra, rest, matchLast).c_str());
                        std::printf("%s\n", gTerrainMapperView.matchGridTest(gridFrom, gridTo).c_str());
                    } else
                    std::printf("%s\n", gTerrainMapperView.refCheckOf(matchEra, rest, matchLast).c_str());
                } else if (matchEra >= 0) std::printf("match: %s\n", narrow(gTerrainMapperView.matchTestOf(matchEra, matchName, uint16_t(matchTile))).c_str());
                if (pageArch == 0) gTerrainMapperView.showNewPage();
                else if (pageArch > 0 && !gTerrainMapperView.newPageTest(pageArch, pageEra, dialogArg.find('!') != std::string::npos)) std::printf("no border of archetype %d in tileset %d\n", pageArch, pageEra);
                else if (pageArch > 0 && dialogArg.size() > 2 && dialogArg.compare(dialogArg.size() - 2, 2, "!m") == 0)  // (...!m: then Match by offset from the first rect)
                    std::printf("match: %s\n", narrow(gTerrainMapperView.matchTest()).c_str());
                if (name == "canvases") std::printf("%s", gTerrainMapperView.canvasesText().c_str());  // (<era>/canvases: each terrain's canvas and map)
                if (!newOn.empty()) {
                    std::vector<std::string> f{""};
                    for (char c : newOn)
                        if (c == ':') f.emplace_back();
                        else f.back() += c;
                    f.resize(4);
                    std::printf("%s\n", gTerrainMapperView.newOnTest(std::atoi(f[0].c_str()), widen(f[1]), widen(f[2]), widen(f[3])).c_str());
                    if (repeatTest) std::printf("%s\n", gTerrainMapperView.repeatTest(repeatFrom, repeatMixed).c_str());
                    if (!clicks.empty()) std::printf("%s\n", gTerrainMapperView.clicksTest(clicks).c_str());
                }
                if (!dupOn.empty())  // (several: border;border, each a copy of the terrain)
                    for (size_t at = 0; at < dupOn.size();) {
                        const size_t end = std::min(dupOn.find(';', at), dupOn.size());
                        const std::string one = dupOn.substr(at, end - at);
                        const size_t eq = one.find('=');
                        if (gTerrainMapperView.selectByName(name)) {
                            std::printf("%s\n%s\n", gTerrainMapperView.canvasText().c_str(), gTerrainMapperView.mapText().c_str());
                            std::printf("%s\n", gTerrainMapperView.duplicateTest(widen(one.substr(0, eq)), eq == std::string::npos ? 0 : std::atoi(one.c_str() + eq + 1)).c_str());
                        }
                        at = end + 1;
                    }
                gTerrainMapperView.useDefaultLayout();
                std::printf("%s", gTerrainMapperView.sideText().c_str());
                std::printf("%s\n", gTerrainMapperView.state().c_str());
                static std::unique_ptr<isomrules::DuplicateDialog> dupShot;  // (now: the file's rules are in)
                if (dupStep >= 0 && !name.empty()) {  // (its terrain: the name after the tileset's "<era>/")
                    const std::string t = name.find('/') != std::string::npos ? name.substr(name.find('/') + 1) : name;
                    if (!gTerrainMapperView.selectByName(t)) std::printf("no terrain named %s\n", t.c_str());
                }
                if (dupStep >= 0 && (dupShot = gTerrainMapperView.dupDialogShot(dupStep))) shown = dupShot.get();
            } else if (dialogArg.rfind("passages:", 0) == 0) {  // passages:<file>[|<row>]: the Ramp and bridge mapper with that file, on the tileset of its first mapping (--cmbw: the mod's)
                std::string f = dialogArg.substr(9);
                int row = 0;
                if (const size_t bar = f.rfind('|'); bar != std::string::npos) row = std::atoi(f.c_str() + bar + 1), f.resize(bar);
                gPassagesView.openForShot(std::filesystem::u8path(f), row);
                shown = &gPassagesView;
            } else if (dialogArg == "newproject") shown = &projectShot;
            else if (dialogArg.rfind("kitgallery", 0) == 0) {  // kitgallery[:<scroll>]: View > Control kit, scrolled down that far (px)
                shown = &gKitView;
                gKitView.scroll = dialogArg.size() > 11 ? std::max(0, std::atoi(dialogArg.c_str() + 11)) : 0;
            }
            else if (dialogArg.rfind("import:", 0) == 0) {  // import:<file>|<step 1 to 4>[|<build folder>]: File > Import a project at that step
                static ImportWizardView importShot(defaultProjectsFolder().make_preferred().wstring());
                static stardraft::kit::Dialog importDlg;
                const draw::Point sz = importWizardSetup(importDlg, importShot);
                std::vector<std::string> parts;
                for (size_t at = 7;;) {
                    const size_t bar = dialogArg.find('|', at);
                    parts.push_back(dialogArg.substr(at, bar == std::string::npos ? std::string::npos : bar - at));
                    if (bar == std::string::npos) break;
                    at = bar + 1;
                }
                if (!parts[0].empty()) importShot.setFile(fs::path(widen(parts[0])));
                if (parts.size() > 2 && !parts[2].empty()) importShot.setBuildFolder(fs::path(widen(parts[2])));
                const int step = parts.size() > 1 ? std::atoi(parts[1].c_str()) : 1;
                for (int k = 1; k < step; ++k) importShot.stepped(kImportNext);
                std::printf("import: step %d of 4\n", importShot.step() + 1);
                for (int k = 0; k < 3 && importShot.step() == 3; ++k) std::printf("summary %d:\n%s\n", k + 1, narrow(importShot.summaryText(k)).c_str());
                shown = &importDlg, width = sz.x, height = sz.y;
            }
            else if (dialogArg == "scmscx" || dialogArg.rfind("scmscx:", 0) == 0)  // scmscx[:<query>[|<row>]]: File > Import from SCMSCX, searched (and that row downloaded and opened: sdl_scmscx.inc)
                shown = scmscxShot(dialogArg.size() > 7 ? dialogArg.substr(7) : std::string(), width, height);
            else if (dialogArg == "prompt") shown = &promptShot;
            else if (dialogArg == "numbers") shown = &numbersShot;
            else if (dialogArg == "listpick") shown = &pickShot;
            else if (dialogArg == "symmetry-options") {
                gState.ed->setMirrors(1);
                const auto size = SymmetryOptionsPanel::preferredSize();
                width = size.x, height = size.y;
                gSymmetryOptions.setSize(width, height);
                gSymmetryOptions.refresh();
                shown = &gSymmetryOptions;
            }
            else if (dialogArg == "overlays") shown = overlaysShot(width, height);  // the Overlays window (sdl_overlays_panel.inc)
            else if (dialogArg == "toolpopout") shown = toolPopoutShot();  // (core/views_toolstrip.inc)
            else if (dialogArg == "blockpick" || dialogArg == "blockpick:cond") shown = &blockShot;
            else if (dialogArg == "blockpick:step") shown = &stepShot;
            else if (dialogArg.rfind("blockhelp:", 0) == 0) shown = &gSdlBlockHelp, gSdlBlockHelp.setBlock(dialogArg.substr(10));  // a block's help page (--size 460x600)
            else if (mapShot.view) shown = mapShot.view;
            else if (valueShot) shown = valueShot.get();
            else if (draw::View* notes = sdlChangelogShot(dialogArg, width, height)) shown = notes;  // html:<file>, changelog, changelog:offline (sdl_updates.inc)
            else if (draw::View* help = sdlHelpShot(dialogArg, width, height)) shown = help;  // help[:<topic>], help:search:<words> (sdl_help.inc)
            else if (draw::View* report = sdlSimReportShot(dialogArg, width, height)) shown = report;  // simreport:mining|combat (sdl_simulation.inc)
            else if (dialogArg == "modunit") {  // File > Mod > New unit's form, with the open mod
                sdlDataLoad();
                static ModUnitForm form(0);
                shown = &form.view, width = form.view.size().x, height = form.view.size().y;
            }
            msgbox::MessageView messageShot;
            TipView tipShot;
            if (dialogArg == "about") {
                shown = &gAboutView;
                const draw::Point sz = AboutView::size();
                width = sz.x, height = sz.y;
            } else if (dialogArg == "message") {
                shown = &messageShot;
                messageShot.b.text = L"Save changes to the map? This text is long, so that it wraps to a second line in the box.";
                messageShot.b.icon = msgbox::Icon::Question;
                messageShot.b.buttons = {{L"&Save", 0}, {L"Do &not save", 1}, {L"Cancel", 2}};
                messageShot.b.cancel = 2;
                const draw::Point sz = messageShot.layout(kit_sdl::measuringCanvas());
                width = sz.x, height = sz.y;
            } else if (dialogArg == "message:projectvalues") {  // Convert map to project, for a map with its own unit values (createProject)
                shown = &messageShot;
                messageShot.b = sdlYesNoBox(projectValuesQuestion(), shellTr(L"Move values"), shellTr(L"Keep them in the map"));
                const draw::Point sz = messageShot.layout(kit_sdl::measuringCanvas());
                width = sz.x, height = sz.y;
            } else if (dialogArg == "message:build" || dialogArg == "message:delete") {
                // Build's question for a map that StarCraft will not start (shellAskYesNo), or the Triggers' question
                // before Delete (trigAskDelete): the boxes those calls show, with the second button's focus.
                shown = &messageShot;
                std::wstring problems = playabilityText();
                if (problems.empty()) problems = L"\x2022 At least one player must be human\r\n";  // (a map that StarCraft starts: a sample problem)
                messageShot.b = dialogArg == "message:build" ? sdlYesNoBox(buildAnywayQuestion(problems), L"&Build", L"Do &not build")
                                                             : sdlTrigDeleteBox(L"Delete the trigger \"Spawn the waves\"?");
                const draw::Point sz = messageShot.layout(kit_sdl::measuringCanvas());
                width = sz.x, height = sz.y;
            } else if (dialogArg == "message:start") {  // the start locations question before a save (confirmStartLocations)
                shown = &messageShot;
                std::vector<std::string> problems = appState().ed ? appState().ed->startLocationProblems() : std::vector<std::string>{};
                if (problems.empty()) problems = {"Player 1 owns units but has no start location"};  // (a map that has them: a sample)
                messageShot.b = msgbox::makeBox(startLocationsQuestion(problems),
                                                {shellTr(L"&Place them"), shellTr(L"&Save anyway"), shellTr(L"Cancel")}, msgbox::Icon::Question);
                messageShot.b.check = shellTr(L"Do not &ask again");
                const draw::Point sz = messageShot.layout(kit_sdl::measuringCanvas());
                width = sz.x, height = sz.y;
            } else if (dialogArg == "error") {  // an error box (shellErrorBox: the error icon and OK)
                shown = &messageShot;
                messageShot.b.text = L"Could not write /home/user/maps/(4)Bottleneck.scx: the folder is read-only.";
                messageShot.b.icon = msgbox::Icon::Error;
                messageShot.b.buttons = {{L"OK", 0}};
                const draw::Point sz = messageShot.layout(kit_sdl::measuringCanvas());
                width = sz.x, height = sz.y;
            } else if (dialogArg == "tip") {
                shown = &tipShot;
                tipShot.text = shellKeysText(L"Zoom in (Ctrl+Plus): the map shows larger; the tooltip wraps a text this long at 360 px");  // (macOS: the Mac symbols)
                const draw::Point sz = tipShot.measure(kit_sdl::measuringCanvas());
                width = sz.x, height = sz.y;
            }
            // A few frames: the first fills the font atlas with the glyphs the text needs; the last is the picture.
            SDL_GPUTextureCreateInfo ti{};
            ti.type = SDL_GPU_TEXTURETYPE_2D;
            ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            ti.width = uint32_t(width), ti.height = uint32_t(height), ti.layer_count_or_depth = 1, ti.num_levels = 1;
            SDL_GPUTexture* tex = SDL_CreateGPUTexture(device, &ti);
            if (!tex) return std::fprintf(stderr, "snapshot texture: %s\n", SDL_GetError()), 1;
            if (shown != &root) {  // a dialog's view takes the inputs (sdl_menus.inc), as the window over the main window
                gShotView = shown, gShotViewSize = {width, height};
                host.snapshotInput(*shown, width, height, {});
            }
            startLap("to the first frame");
            if (loadingArg) {  // (the open's steps stay in gLoading: the view shows them again)
                gLoading.on = true;
                root.relayout();
                for (const std::wstring& l : gLoading.lines) std::printf("loading: %s\n", narrow(l).c_str());
            }
            host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            // The first paint queues the visible recent-map pictures. Snapshot runs wait for those
            // jobs only, without writing the user's cache or changing their recent history.
            if (mapArg.empty() && shown == &root) {
                recentPreviewsWait();
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            }
            startLap("first frame");
            if (!trigSelArg.empty()) sdlTrigFocusFirstValue();  // (the pane's hit areas are the first frame's)
            if (trigPopArg != -1) sdlTrigPopShot(trigPopArg), host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            if (ctTextArg) {
                sdlClassicEditText();
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            }
            if (!ctArg.empty()) sdlClassicTrigPopShot(ctArg), host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            if (!textPopArg.empty()) sdlTextPopShot(textPopArg), host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            if (!inputArgs.empty()) {  // the keys and the mouse after the first frame (the rail's items are the first frame's), then a frame more
                // Each key and text goes to the window that takes input now: the main window, or a dialog or pop-out
                // that an input opened (sdl_menus.inc: sdlShotTarget); the mouse to the window under its point. While a modal one shows, its loop takes the next inputs
                // (the modal hook); with none left it closes, as Esc closes it.
                // A second frame first: a view that places its parts from the last paint's size (the New page's block)
                // is where the user sees it, as a window has painted more than once before a user's first input.
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                if (gKpi) std::printf("kpi: startup %.1f\n", processAgeMs());
                gShotInputs.assign(inputArgs.begin(), inputArgs.end());
                // (--script's frame <file>: this frame's picture, also while a pop-out has the inputs)
                const auto frameFile = [&] {
                    if (gShotFrameFile.empty()) return;
                    if (!writeSnapshot(device, tex, width, height, gShotFrameFile)) std::printf("frame: could not write %s\n", gShotFrameFile.c_str());
                    gShotFrameFile.clear();
                };
                host.setSnapshotModalHook([&](draw::View&) {
                    const bool more = sdlShotInputNext();
                    if (more && !gShotFrameFile.empty()) {
                        host.setSnapshotDialogs(true);
                        host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                        host.setSnapshotDialogs(false);
                        frameFile();
                    }
                    return more;
                });
                for (;;) {
                    // (each input's time without its input lines, for --script's stats)
                    const double linesBefore = gInputLineMs;
                    const char kind = gShotInputs.empty() ? '-' : gShotInputs.front().first;
                    const auto i0 = std::chrono::steady_clock::now();
                    if (!sdlShotInputNext()) break;
                    const double inputMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - i0).count() - (gInputLineMs - linesBefore);
                    sdlSoakInput(inputMs);
                    // (a frame after each: the views lay out and the map's scene takes the change, as between a user's inputs)
                    host.snapshotTimers(20);
                    const auto t0 = std::chrono::steady_clock::now();
                    host.setSnapshotDialogs(!gShotFrameFile.empty());
                    host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                    host.setSnapshotDialogs(false);
                    for (int n = 0; host.keysHeld() && n < 50; ++n) {  // (a pop-out opens after a frame, and takes the next inputs: TRG-245)
                        runPosted();
                        host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                    }
                    const double frameMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    sdlSoakFrame(frameMs);  // (--script stats)
                    if (gKpi) std::printf("kpi: %c input %.2f frame %.2f\n", kind, inputMs, frameMs);
                    frameFile();
                }
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
                host.setSnapshotModalHook(nullptr);
                const bool quick = sdlQuickPickTyping(), collabPop = sdlCollabPopoverOpen(), measurement = simMeasurementWindowShown();
                sdlFloatPaletteInputEnd(host, root);  // (host.snapshotInputEnd; the floating palette's window stays in the picture)
                sdlQuickPickInputEnd(host, root, quick);  // (and the quick picker's)
                sdlCollabPopoverInputEnd(host, root, collabPop);  // (and the collaborative editing session's pop-out)
                simMeasurementInputEnd(measurement);  // (and the movable measurement windows)
            }
            if (!commandArgs.empty()) {  // the menu commands after the first frame, then a frame more
                for (const std::string& c : commandArgs) popShotOpen([&c] { sdlCommandShot(c); });  // (a box that it opens and a --box answers shows)
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            }
            if (shown == &root && (!gState.ed || !gState.ed->isOpen())) {
                recentPreviewsWait();
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            }
            if (!exportModArg.empty()) exportGameMod(widen(exportModArg)), std::printf("mod export: %s\n", narrow(gState.message).c_str());
            if (!saveAsArg.empty()) std::printf("%s\n", mapSaveRoundTrip(fs::path(widen(saveAsArg))).c_str());  // (the status bar: Saved ...)
            if (pieArg) {  // the pie after the first frame (the map is placed), then a frame more
                sdlPieShot();
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            }
            if (!rclickArgs.empty()) {  // the right clicks after the first frame (the panes are placed), then a frame more
                // (a dialog's title, as its window has it: Report feedback names it)
                const std::wstring title = dialogArg == "options" ? L"Program options" : dialogArg == "about" ? L"About StarDraft 2"
                                         : dialogArg.rfind("blockhelp:", 0) == 0 ? L"Block help" : L"";
                for (const std::string& r : rclickArgs) sdlRightClickShot(r, shown == &root ? nullptr : shown, title);
                host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            }
            // STARDRAFT_RCLICK_GRID=<step>: a right click on each point of a grid over the window on top, after the inputs
            // (tools/feedback_names.py sets it for the cases of tools/sdl_snapshots.py).
            if (const char* grid = std::getenv("STARDRAFT_RCLICK_GRID"))
                sdlRightClickGrid(std::atoi(grid), shown == &root ? nullptr : shown, dialogArg.rfind("options", 0) == 0 ? L"Program options" : L"");
            // The map's sprites and the palettes' pictures load over a few frames: frames until they are all there (as
            // the Windows program paints while images are pending).
            extern int gPaletteArtLeft;  // (sdl_pictures.inc)
            // (100 frames, and at least 3 s: the HD tiles read on a worker, whatever a frame takes)
            const auto waitStart = std::chrono::steady_clock::now();
            for (int k = 0; (k < 100 || std::chrono::steady_clock::now() - waitStart < std::chrono::seconds(3)) &&
                            (renderer.stats().imagesPending > 0 || gPaletteArtLeft > 0);
                 ++k)
                gPaletteArtLeft = 0, host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            host.snapshot(*shown, tex, width, height, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            const bool ok = writeSnapshot(device, tex, width, height, snapshot);
            std::printf("%s %s\n", ok ? "wrote" : "could not write", snapshot.c_str());
            if (!ok) status = 1;
            if (pieArg) sdlPieShotRelease();  // (after the picture: letting go of Space paints with the slice's terrain)
            if (noInstallArg || !pickInstallArg.empty() || !pickModArg.empty())  // the start page's banner (no install found), as the picture shows it
                std::printf("start page: banner %s; note: %s; game data %s\n", gStartView.bannerShown() ? "shown" : "not shown",
                            gStartView.installNote.empty() ? "none" : narrow(gStartView.installNote).c_str(), gDataOk ? "open" : "not open");
                std::printf("start page: mod %s\n", gStartView.modReady ? "ready" : "not ready");
            sdlChangelogShotLines(dialogArg, shown == &root);  // (the HTML view's layout, the release notes, the top bar's Update)
            sdlHelpShotLines(shown == &gHelpView);  // (the help window: its page, its place, its list)
            if (gOptionsView.tab() >= 0) std::printf("options tab %d: content %d px high\n", gOptionsView.tab(), gOptionsView.contentHeight());
            if (shown == &gOptionsView && gOptionsView.tab() == optionsview::kTabCount - 1)  // (Integrations: the setup commands and the JSON entry, for each kind of package)
                for (const auto packaged : {releases::Packaged::None, releases::Packaged::AppImage, releases::Packaged::Flatpak})
                    for (const int kind : {0, 1, 2}) {  // (Claude Code, Codex, JSON)
#ifdef _WIN32
                        const fs::path server = L"C:\\Star Draft\\stardraft-cli.exe", folder = L"D:\\";
#else
                        const fs::path server = L"/Star Draft/stardraft-cli", folder = L"/Ann's $maps";
#endif
                        const auto words = sdlAgentWords(sdlAgentStart(packaged, server, L"/My apps/StarDraft.AppImage"), folder);
                        std::wstring setup = kind == 2 ? sdlAgentJson(words) : sdlAgentCommand(kind, words);
                        std::erase(setup, L'\n');
                        std::printf("agent setup: %s\n", narrow(setup).c_str());
                    }
            if (shown == &gOptionsView && gOptionsView.shortcuts().visible()) {  // (Keyboard shortcuts: the commands that show, and the parts' places)
                for (const std::string& l : gOptionsView.shortcuts().lines()) std::printf("shortcuts: %s\n", l.c_str());
                if (hasCheck("shortcuts")) gOptionsView.shortcuts().printParts(gOptionsView.shortcuts().frame().left, gOptionsView.shortcuts().frame().top);
            }
            if (hasCheck("dock")) sdlDockCheck("dock");
            if (edgeDragArg) sdlEdgeDragCheck();  // (after the picture: it moves the camera and makes a location)
            if (hasCheck("dragkeys")) sdlDragKeysCheck();  // (after the picture: it changes the map)
            if (hasCheck("pasteobjects")) sdlPasteObjectsCheck();  // (after the picture: it changes the map)
            if (midPanArg) sdlMidPanCheck();  // (after the picture: it moves the camera)
            if (hasCheck("window")) sdlWindowCheck(mapArg.empty() ? snapshot : mapArg);  // (no map: the picture is the file)
            if (cursorsArg) sdlCursorChecks();  // (after the picture: it changes the mode and the camera)
            if (hasCheck("menus")) sdlMenuCheck();
            if (hasCheck("keymap")) sdlKeymapCheck();  // (core/keymap.inc: the default keys' rules)
            if (hasCheck("unitsearch")) sdlUnitSearchCheck();  // (a unit is found by each of its names)
            if (hasCheck("names")) sdlNamesCheck();  // (after the inputs: a map saved and opened again)
            if (hasCheck("dynamic")) sdlDynamicCheck();  // (after the inputs: the Dynamic triggers page, the map saved and opened again)
            if (hasCheck("clipboard")) std::printf("clipboard: \"%s\"\n", gClipboardArg.c_str());
            if (hasCheck("ui")) std::printf("ui after: %s\nstate after: %s\n", sdlShotUi().c_str(), sdlShotState().c_str());  // (after the right clicks: what they opened)  // (after the inputs and right clicks: Copy position, Copy edges)
            for (const std::string& c : checkArgs)
                if (c.rfind("filewatch:", 0) == 0) fileWatchTest(c.substr(10));
                else if (c.rfind("trigfile:", 0) == 0) trigFileTest(c.substr(9));
                else if (c.rfind("agentsetup:", 0) == 0)  // (Set up, with the agents' programs of that folder only)
                    for (const int agent : {0, 1})
                        std::printf("agent add %s: %d\n", narrow(kAgentPrograms[agent].name).c_str(),
                                    int(sdlAgentAdd(agent, {L"/Star Draft/stardraft-cli", L"mcp", L"--workspace", L"/Ann's $maps"}, {fs::path(widen(c.substr(11)))})));
            if (hasCheck("overlaynames")) sdlOverlayNamesCheck();
            if (hasCheck("mapsettings")) sdlMapSettingsCheck();  // (after the inputs)
            if (hasCheck("trignames")) {
                std::string s = "names:";
                for (const TriggerNode& r : gTE.set.roots) {
                    if (r.children.empty()) continue;
                    s += " " + r.name + ":";
                    for (size_t k = 0; k < r.children.size(); ++k) s += (k ? ", " : " ") + r.children[k].name;
                    s += ";";
                }
                std::printf("%s\n", s.c_str());
            }
            if (hasCheck("noteimages") && notesSync()) {  // each image of the notes, and whether its picture shows
                for (const MapNote& n : gNotes.notes.items)
                    if (n.kind == MapNote::Kind::Image) std::printf("note image: \"%s\" %s\n", n.name.c_str(), notesPicture(n.picture, 64) ? "shows" : "has no picture (WRONG)");
            }
            if (hasCheck("hiddenlocs") && gState.ed) {
                const std::set<int>& hidden = hiddenLocations(*gState.ed);
                const auto kept = gState.ed->mapValue("HiddenLocations");
                const auto* list = kept ? std::get_if<std::vector<std::string>>(&*kept) : nullptr;
                std::printf("hidden locations: %zu hidden, %d of them show, %zu in the map's data, %zu far outside shown, %zu selected\n", hidden.size(),
                            int(std::count_if(hidden.begin(), hidden.end(), [](int i) { return locationShows(*gState.ed, i); })), list ? list->size() : size_t(0), gHiddenLocs.shown.size(), gState.ed->selectedLocations().size());
            }
            if (hasCheck("trigblocks")) sdlTrigBlocksCheck();  // (after the inputs)
            if (hasCheck("codepane")) sdlTrigCodePaneCheck();
            if (hasCheck("triggerslocked")) sdlCollabLockCheck();  // (after the inputs: a shared map's triggers, sdl_collab.inc)
            if (hasCheck("dataform")) sdlDataFormCheck();  // (the last paint's parts)
            if (hasCheck("datatable")) sdlDataTableCheck();
            if (hasCheck("resize")) sdlResizeCheck();  // (Crop or extend: its dialog, or the change its OK made)
            if (hasCheck("windowpicture")) {  // (Report feedback's Add screenshot: the main window's picture, as the program takes it)
                FeedbackPicture p;
                const bool ok = sdlWindowPicture(p);
                std::set<uint32_t> colors;
                for (size_t i = 0; ok && i + 3 < p.rgba.size() && colors.size() < 100; i += 4 * 97)
                    colors.insert(uint32_t(p.rgba[i]) | uint32_t(p.rgba[i + 1]) << 8 | uint32_t(p.rgba[i + 2]) << 16);
                std::printf("window picture: %s %dx%d, %zu colors (of 100 looked for)\n", ok ? "taken" : "not taken (WRONG)", p.w, p.h, colors.size());
            }
            if (hasCheck("screenshot") && gShotPaint)  // (Report feedback's screenshot dialog: the strokes that stay, the marked pixels)
                std::printf("screenshot: strokes %zu, marked pixels %zu, undo %s\n", gShotPaint->strokes(), gShotPaint->markedPixels(),
                            gShotPaint->strokes() ? "on" : "off");
            if (hasCheck("devfeatures")) sdlDevFeaturesCheck();  // (the features of 1.0)
            if (hasCheck("maphistory")) sdlMapHistoryCheck();  // (Edit > Map history: the entries of the map)
            if (hasCheck("timeline")) sdlTimelineCheck();      // (View > Panels > Timeline: the state that shows)
            if (hasCheck("timelineway")) sdlTimelineWayCheck();  // (its first way back over a long history)
            if (hasCheck("recolor")) sdlRecolorCheck();  // (Tools > Cosmonarchy > Recolor preview: its line and its preview)
            if (std::string out; hasCheck("protect") && protectCheck("protect", out)) std::printf("%s", out.c_str());  // (after the inputs: core/protected_layer.inc)
            if (hasCheck("classictext")) sdlClassicTextCheck();  // (the text window: apply, undo, an error)
            if (hasCheck("classicrows")) sdlClassicRowsCheck();  // (the selected trigger's rows and the Comments they write)
            if (hasCheck("est") && gSdlPage.est) std::printf("%s\n", gSdlPage.est->checkLine().c_str());  // (the establishing shot's page and its page list)
            if (hasCheck("players") && appState().ed && appState().ed->isOpen()) {  // (the map's races and the Players page's race list)
                std::string races, list;
                for (int p = 0; p < 8; ++p) races += (p ? "," : "") + std::to_string(int(appState().ed->player(p).race));
                for (const auto& [race, name] : playerRaces()) list += (list.empty() ? "" : ",") + narrow(name);
                std::printf("players: races=%s list=%s\n", races.c_str(), list.c_str());
                PlayersValues shown;
                sdlPlayersLoad(shown);
                std::printf("players notes: %s\n", narrow(shown.problemsText).c_str());
            }
            for (const std::string& c : checkArgs)  // (the map's renderer, after the picture: sdl_map_image.inc)
                if (c.rfind("drawfuncs:", 0) == 0) sdlDrawFuncsCheck(c.substr(10));
            if (untitledArg) {  // (the project's folder goes: a snapshot leaves nothing)
                const EudProject* pr = activeProject();
                std::printf("untitled: an unsaved project %s (%s)\n", isUnsavedProject(pr) ? "yes" : "(WRONG)", pr ? narrow(pr->folder().filename().wstring()).c_str() : "none");
                if (gActive >= 0 && gActive < int(gDocs.size())) dropUnsavedProject(gDocs[size_t(gActive)].project);
            }
            SDL_WaitForGPUIdle(device);
            SDL_ReleaseGPUTexture(device, tex);
            gPopShot.frame.reset();  // (before the root view goes)
            if (gShotView) host.snapshotInputEnd();  // (a dialog's window for its inputs goes before its view; also with no inputs)
            gShotView = nullptr;
        } else {
            // The first size is already in the display's free area (fitMainWindow sets the size in points next): macOS
            // takes a window as large as the free area as zoomed, and SDL keeps that first size as the window's own
            // (after full screen it came back that large, wider than a small display).
            int showW = width, showH = height;
            if (SDL_Rect area{}; !sizeArg && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area) && area.w > 0 && area.h > 0)
                showW = std::min(width, area.w * 9 / 10), showH = std::min(height, area.h * 9 / 10);
            gpustart::presentingNow();  // (the first frames: the driver may stop there)
            if (!host.show(root, L"StarDraft", showW, showH)) return std::fprintf(stderr, "could not open a window\n"), 1;
            updateTitle();  // (the window exists now: its title is the open map's)
            if (!sizeArg) fitMainWindow(width, height);
            if (SDL_Window* mw = host.mainWindow()) sdlMainWindowShown(mw, testRun);  // (macOS: the document window, the sheets)
            sdlFloatPaletteSetup();  // (the floating palette's window opens over it, at its place: sdl_palette_float.inc)
            sdlNativeMenusReset(), rebuildMenus();  // (macOS: the system's menu bar in place of SDL's, now that the window is there)
            const bool managed = !gMcpSession.empty();
            sdlWindowsShown(testRun || managed);  // (skip startup prompts in a managed editor)
            if (!testRun && !managed) sdlHelpOnlineStart();
            sdlFileWatchTick();
            if (!testRun && !managed) sdlUpdatesAtStart();
            if (!managed) sendPendingFeedback();
            if (managed && !mcpStart()) return std::fprintf(stderr, "Could not initialize the MCP editor session\n"), 1;
            host.setAnimating(true);  // (the frames while something changes or moves: sdlFrameClock)
            host.setFrameClock(sdlFrameClock);
            host.run();
            if (gWinTestWrong) status = 1;
        }
        // The map view's texture and the scene's state go before the device; the views before the host.
        isomRulesShutdown();  // (the isom terrain editor's worker: before the views and the game data go)
        gNewView.stopPreview();  // (the New map page's preview worker: before the ramp planner's caches go at exit)
        picturesShutdown();  // (the pictures' worker: before the game data go; core/pictures_model.inc)
        remixShutdown();  // (the Remix brush's worker: before the caches it uses go at exit; core/remix_tool.inc)
        releaseMapTexture();
        gRoot = nullptr;
        gHost = nullptr, gHostGone = true;
    }
    releasePaletteArt();  // its pictures' textures: before the device goes
    releaseDataPictures();  // the Data pictures' textures too (core/views_data_pictures.inc)
    sdlDataInterfaceRelease();  // (sdl_data_interface.inc)
    sdlDataWiresRelease();   // the pictures of a mod's wireframes, and their jobs (sdl_data_wires.inc)
    sdlDataArtRelease();     // the shown frame of a mod's graphics, and their jobs (sdl_data_art.inc)
    sdlDataExtrasRelease();  // the Display section's wireframes (sdl_data_extras.inc)
    gSdlBriefing.silence();          // the preview's sounds and music: their streams before SDL_Quit destroys them
    gSdlBriefing.releasePictures();  // the briefing's portraits (sdl_briefing.inc): their textures before the device goes
    kit_sdl::unloadIconAtlases();
    gRenderer = nullptr;
    gDevice = nullptr;
    renderer.shutdown();
    gpustart::ended();
    SDL_Quit();
    return status;
}
