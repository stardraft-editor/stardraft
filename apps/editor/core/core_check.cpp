// Compiles the editor's portable core (core.inc) with no Win32 headers off Windows (only apps/common/wintypes.h's value
// types). Nothing runs: the build is the check. CMake target editor_core_check; CI builds it on Linux and macOS.

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <chrono>
#include <future>
#include <tuple>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <span>  // (core/views_map_props.inc: mapSizes)
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <atomic>
#include <climits>
#include <thread>
#include <unordered_map>

#include <mutex>

#include "tr.h"
#include "text_codec.h"
#include "http.h"  // apps/common: the GitHub requests (core/releases.inc)
#include "update.h"  // apps/common: the self-update's file steps (core/releases.inc)
#include "crash_report.h"  // apps/common: sending crash reports (core/releases.inc)
#include "build_stamp.h"  // apps/common: the build's commit (core/releases.inc)
#include "text_field.h"  // the kit's text field (the tool strip's number edit); outside core.inc's namespace
#include "view.h"
#include "../shell.h"
#include "wintypes.h"
#include "canvas.h"
#include "view.h"
#include "text_field.h"
#include "rich_field.h"
#include "dropdown.h"
#include "list_view.h"
#include "check_box.h"
#include "slider.h"
#include "tab_strip.h"
#include "button.h"
#include "dialog.h"
#include "label.h"
#include "link.h"
#include "progress_bar.h"
#include "icon_button.h"
#include "tree_view.h"
#include "scroll_view.h"
#include "badge.h"
#include "card.h"
#include "stepper.h"
#include "form.h"
#include "html_view.h"
#include "../shell.h"
#include "../res/ui_icons.h"
#include "stardraft/commands.h"
#include "stardraft/classic_text.h"
#include "stardraft/dat_checks.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/dat_units.h"  // the converted values on the Data form (core/data_model.inc)
#include "stardraft/help.h"  // the help pages (core/views_help.inc)
#include "stardraft/campaign_values.h"  // core/saved_values.inc
#include "stardraft/dat_preview.h"  // the .dat preview (core/views_data_form.inc, core/map_scene.inc)
#include "stardraft/map_gen.h"  // the Generate map page (core/views_new_page.inc)
#include "stardraft/remix_run.h"  // the Remix brush's fill (core/remix_tool.inc)
#include "stardraft/terrain_learn.h"  // (the Generate map page: Other maps' tilesets)
#include "stardraft/project_import.h"
#include "stardraft/creep.h"
#include "stardraft/editor.h"
#include "stardraft/area_measurement.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_mod.h"
#include "stardraft/media.h"  // a picture for a command icon (core/data_art.inc)
#include "stardraft/iscript.h"  // a mod's animation scripts (core/data_scripts.inc)
#include "stardraft/mod_art.h"  // a mod's graphics (core/data_art.inc)
#include "stardraft/firegraft.h"
#include "stardraft/mission_choices.h"
#include "stardraft/ui_screen.h"
#include "stardraft/mod_interface.h"  // a mod's cursors, resource icons and player colors (core/data_interface.inc)
#include "stardraft/mod_wires.h"  // a mod's wireframes (core/data_wires.inc)
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_changes.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_languages.h"  // a mod in one language (core/views_mod_language.inc)
#include "stardraft/sfx_list.h"
#include "stardraft/mod_data.h"  // maps with a mod (core/mod_maps.inc)
#include "stardraft/process.h"
#include "stardraft/project_build.h"  // the build's steps (core/project_build.inc, core/triggers_model.inc)
#include "stardraft/eptrace.h"  // epTrace's report (core/project_page.inc)
#include "stardraft/game_watch.h"  // the map in a running StarCraft (core/game_watch.inc)
#include "stardraft/game_data.h"
#include "stardraft/mods/cmbw.h"
#include "stardraft/mods/cmbw_table_edit.h"
#include "stardraft/mods/terrain_rules.h"
#include "stardraft/mods/tile_join.h"
#include "stardraft/mods/tile_match.h"
#include "stardraft/mods/tile_sets.h"
#include "stardraft/pathing.h"
#include "stardraft/pathing_regions.h"
#include "stardraft/portraits.h"  // the briefing's portraits (core/views_briefing.inc)
#include "stardraft/previews.h"  // the tile pictures (core/views_tiles.inc)
#include "map_preview.h"  // apps/quicklook: preview::tileColors (core/views_isom_rules.inc: the mapper's minimap)
#include "stardraft/portraits.h"  // the portraits' clips (core/data_pictures.inc)
#include "stardraft/sprites.h"  // the image player (core/data_pictures.inc)
#include "stardraft/bullet_sim.h"  // ... and its bullets
#include "stardraft/scene.h"
#include "stardraft/settings.h"
#include "stardraft/hd_assets.h"
#include "stardraft/isom_lay.h"
#include "stardraft/history_walk.h"
#include "stardraft/player_colors.h"  // the player color picker (core/views_color_pop.inc)
#include "stardraft/msqc.h"
#include "stardraft/png_writer.h"  // File > Export map image (core/map_image.inc)
#include "stardraft/terrain.h"
#include "stardraft/terrain_mirror.h"
#include "stardraft/tileset.h"
#include "stardraft/wireframes.h"
#include "stardraft/terrain_gen.h"
#include "stardraft/terrain_stamp.h"
#include "stardraft/bridges.h"
#include "stardraft/game_time.h"
#include "stardraft/passages.h"
#include "stardraft/ramps.h"
#include "stardraft/drawing.h"        // (views_triggers_pane.inc: the drawings of Draw on the map)
#include "stardraft/trigger_cards.h"  // (views_command_card.inc: the button sets of the command cards)
#include "stardraft/trigger_menus.h"    // (views_text_menu.inc: the message lines' places)
#include "stardraft/trigger_text_fx.h"  // (views_triggers_pane.inc: a text with an effect)
#include "stardraft/triggers.h"
#include "stardraft/new_map.h"  // (core/map_layers.inc: the scratch map of the layers' terrain)

using namespace stardraft;
namespace fs = std::filesystem;

// (A named namespace: the core declares editor functions and globals that only the program (main_sdl.cpp) defines; this object is never
// linked, and MSVC refuses undefined declarations with internal linkage.)
namespace core_check {
std::wstring trMessage(const std::wstring& message, int depth = 0);  // (ui_lang.h, of the program)
#include "core.inc"
}  // namespace core_check
