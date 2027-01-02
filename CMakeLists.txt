cmake_minimum_required(VERSION 3.20)
project(stardraft LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJCXX)  # (the editor's macOS parts, apps/editor/mac_*.mm: here, before any target)
    # libc++'s lighter std::function (a setting of its own). With the usual one the compiler makes a class with virtual
    # functions and a unique_ptr for each lambda: the editor has thousands, and main_sdl.cpp took more than an hour and more
    # memory than GitHub's macOS machines have (7 GB). It changes std::function's layout, so it is here, for all C++ code.
    add_compile_definitions(_LIBCPP_ABI_OPTIMIZED_FUNCTION)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: the Visual C++ runtime is in the programs (/MT), so they start on a computer with no Visual C++ Redistributable
# (Discord feedback #458; tools/ci/imports_check.py checks it). Before any dependency: all the libraries need the same one.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)  # (for the dependencies that declare an older CMake)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The dependencies are archives, not Git clones: a clone brings a library's whole history (CascLib: most of the download).
# With CMake 3.30 or newer they are fetched with no build folder of their own for each: the setup is faster.
if(POLICY CMP0168)
    cmake_policy(SET CMP0168 NEW)
endif()
include(FetchContent)

# Visual Studio's own build compiles a project's files one after the other: /MP uses all the cores (Ninja does that itself).
# Here, before any target, so the libraries have it too. No source uses C++ modules: no search for them in each file.
if(CMAKE_GENERATOR MATCHES "Visual Studio")
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
endif()
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# CMake 4 refuses dependencies that still declare cmake_minimum_required below 3.5 (CascLib).
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# StormLib: MPQ archive reading/writing (.scm/.scx are MPQ archives)
set(STORM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
# Wide-char paths on Windows so non-ASCII map file names work.
set(STORM_UNICODE ON CACHE BOOL "" FORCE)
# Its own zlib and bzip2, not the system's: a program made on Linux or macOS then needs no libz/libbz2 of the distro.
set(STORM_USE_BUNDLED_LIBRARIES ON CACHE BOOL "" FORCE)
FetchContent_Declare(StormLib
    URL https://github.com/ladislav-zezula/StormLib/archive/refs/tags/v9.30.tar.gz
    URL_HASH SHA256=a709a6b034d206404f5297d85e474371203ff5483639955195d99b737bbf7dfe
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(StormLib)

# CascLib: reads StarCraft: Remastered game data (tilesets etc.) from CASC storage
set(CASC_BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
set(CASC_BUILD_STATIC_LIB ON CACHE BOOL "" FORCE)
set(CASC_UNICODE ON CACHE BOOL "" FORCE)
FetchContent_Declare(CascLib
    URL https://github.com/ladislav-zezula/CascLib/archive/38a34665624b8775bb875274b36191b21c38d97b.tar.gz
    URL_HASH SHA256=3ae220d2154b21121a5f33ef2c1d86c522bde776004fa5e8240cf12e892211dc
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(CascLib)
if(NOT WIN32)  # CascFiles.cpp uses LPDWORD, which CascPort.h defines only on Windows
    target_compile_definitions(casc_static PRIVATE LPDWORD=PDWORD)
endif()

# stb_image_write: PNG output (header only)
FetchContent_Declare(stb
    URL https://github.com/nothings/stb/archive/2c980bb59875b0d32144a71867fbdebb2f77cd20.tar.gz
    URL_HASH SHA256=9a955b1b49a4410088a2e0ee2a9c057c3c907d0c1d75454144cb980aca0ba515
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(stb)

# Monocypher (CC0 / BSD-2): X25519, XChaCha20-Poly1305 and BLAKE2b for shared maps' end-to-end encryption (src/collab.cpp)
FetchContent_Declare(monocypher
    URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz
    URL_HASH SHA256=bc1ca30b1b2654e4e7daf2492c0d204200e55137f23fda6b7142fd7d523bd6b4
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(monocypher)
add_library(monocypher STATIC ${monocypher_SOURCE_DIR}/src/monocypher.c)
target_include_directories(monocypher PUBLIC ${monocypher_SOURCE_DIR}/src)

# Zstandard (BSD-3): a map's history (src/map_history.cpp). Built from its C sources; SOURCE_SUBDIR has no CMakeLists.txt, so
# none of its own programs and options come in.
FetchContent_Declare(zstd
    URL https://github.com/facebook/zstd/archive/refs/tags/v1.5.7.tar.gz
    URL_HASH SHA256=37d7284556b20954e56e1ca85b80226768902e2edabd3b649e9e72c0c9012ee3
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR lib)
FetchContent_MakeAvailable(zstd)
file(GLOB zstdSources ${zstd_SOURCE_DIR}/lib/common/*.c ${zstd_SOURCE_DIR}/lib/compress/*.c ${zstd_SOURCE_DIR}/lib/decompress/*.c)
add_library(zstd_static_lib STATIC ${zstdSources})
target_include_directories(zstd_static_lib PUBLIC ${zstd_SOURCE_DIR}/lib)
target_compile_definitions(zstd_static_lib PRIVATE ZSTD_DISABLE_ASM=1 ZSTD_LEGACY_SUPPORT=0)

# libvpx: the VP8 and VP9 decoders, for the game's portraits (WebM). Built from its C sources only; the configure
# step's output is generated once by tools/gen_libvpx.py into third_party/libvpx/.
FetchContent_Declare(libvpx
    URL https://github.com/webmproject/libvpx/archive/refs/tags/v1.14.1.tar.gz
    URL_HASH SHA256=901747254d80a7937c933d03bd7c5d41e8e6c883e0665fadcb172542167c7977
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(libvpx)  # no CMakeLists of its own: only fetched
include(third_party/libvpx/sources.cmake)
add_library(vpx STATIC ${VPX_SOURCES})
target_include_directories(vpx PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libvpx ${libvpx_SOURCE_DIR})
if(MSVC)
    target_compile_options(vpx PRIVATE /W0)
else()
    target_compile_options(vpx PRIVATE -w)
endif()

# libwebp (BSD-3-Clause): reads WebP pictures, for scmscx.com's minimaps (src/webp_image.cpp). Only the decoder's C sources
# (SOURCE_SUBDIR: its own CMakeLists are not used). A file for an instruction set that the compiler does not target is empty.
FetchContent_Declare(libwebp
    URL https://github.com/webmproject/libwebp/archive/refs/tags/v1.6.0.tar.gz
    URL_HASH SHA256=93a852c2b3efafee3723efd4636de855b46f9fe1efddd607e1f42f60fc8f2136
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)
FetchContent_MakeAvailable(libwebp)
file(GLOB webpSources ${libwebp_SOURCE_DIR}/src/dec/*.c ${libwebp_SOURCE_DIR}/src/dsp/*.c ${libwebp_SOURCE_DIR}/src/utils/*.c)
list(FILTER webpSources EXCLUDE REGEX "/(cost|enc|ssim|lossless_enc)(_[a-z0-9_]+)?\\.c$|/(bit_writer|huffman_encode|quant_levels)_utils\\.c$")  # (the encoder's)
add_library(webp_decoder STATIC ${webpSources})
target_include_directories(webp_decoder PUBLIC ${libwebp_SOURCE_DIR}/src PRIVATE ${libwebp_SOURCE_DIR})
if(MSVC)
    target_compile_options(webp_decoder PRIVATE /W0)
else()
    target_compile_options(webp_decoder PRIVATE -w)
endif()

# Lua 5.1.5 (MIT): runs EUD Editor 3's Lua macros in File > Import a project (src/import_ee3_macros.cpp). EUD Editor 3
# runs them with KopiLua, a port of Lua 5.1, and its macro files use 5.1's `arg` table in vararg functions. Built as
# C++ (Lua's errors are then C++ exceptions, and the C++ functions that the Lua calls unwind cleanly), from the core
# and the base, string, table and math libraries only: no io, os, package or debug library, no lua.c or luac.c.
# lstrlib.c is a copy with changes for the sandbox: the pattern matcher (each match call, each pattern item, and the
# loops of a bracket class, %b and the longest repetition) and the plain find call back into StarDraft
# (stardraft_lua_match_step, stardraft_lua_find_step), which stop a pattern that takes too long or that goes too deep
# into the C stack.
FetchContent_Declare(lua
    URL https://www.lua.org/ftp/lua-5.1.5.tar.gz
    URL_HASH SHA256=2640fc56a795f29d28ef15e13c34a47e223960b0240e8cb0a82d9b0738695333
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(lua)  # no CMakeLists of its own: only fetched
file(READ ${lua_SOURCE_DIR}/src/lstrlib.c LUA_STRLIB)
set(LUA_PATCH_OLD1 "static const char *match (MatchState *ms, const char *s, const char *p) {\n  init:")
set(LUA_PATCH_NEW1 "int stardraft_lua_match_step (void);\nint stardraft_lua_find_step (size_t n);\nstatic const char *match_sd (MatchState *ms, const char *s, const char *p);\nstatic const char *match (MatchState *ms, const char *s, const char *p) {\n  if (!stardraft_lua_match_step()) luaL_error(ms->L, \"pattern too complex or too slow\");\n  return match_sd(ms, s, p);\n}\nstatic const char *match_sd (MatchState *ms, const char *s, const char *p) {\n  init:")
set(LUA_PATCH_OLD2 "      init++;   /* 1st char is already checked */")
set(LUA_PATCH_NEW2 "      if (!stardraft_lua_find_step(l2 + 1)) return NULL;\n      init++;   /* 1st char is already checked */")
set(LUA_PATCH_OLD3 "static int matchbracketclass (int c, const char *p, const char *ec) {")
set(LUA_PATCH_NEW3 "int stardraft_lua_find_step (size_t n);\nstatic int matchbracketclass (int c, const char *p, const char *ec) {")
set(LUA_PATCH_OLD4 "  while (++p < ec) {\n    if (*p == L_ESC) {")
set(LUA_PATCH_NEW4 "  while (++p < ec) {\n    if (!stardraft_lua_find_step(0)) return !sig;\n    if (*p == L_ESC) {")
set(LUA_PATCH_OLD5 "    while (++s < ms->src_end) {\n      if (*s == e) {")
set(LUA_PATCH_NEW5 "    while (++s < ms->src_end) {\n      if (!stardraft_lua_find_step(0)) return NULL;\n      if (*s == e) {")
set(LUA_PATCH_OLD6 "  while ((s+i)<ms->src_end && singlematch(uchar(*(s+i)), p, ep))")
set(LUA_PATCH_NEW6 "  while ((s+i)<ms->src_end && stardraft_lua_find_step(0) && singlematch(uchar(*(s+i)), p, ep))")
set(LUA_PATCH_OLD7 "  init: /* using goto's to optimize tail recursion */")
set(LUA_PATCH_NEW7 "  init: /* using goto's to optimize tail recursion */\n  if (!stardraft_lua_find_step(0)) return NULL;")
foreach(n 1 2 3 4 5 6 7)
    string(FIND "${LUA_STRLIB}" "${LUA_PATCH_OLD${n}}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "Lua: lstrlib.c does not have the text that the sandbox changes (change ${n})")
    endif()
    string(REPLACE "${LUA_PATCH_OLD${n}}" "${LUA_PATCH_NEW${n}}" LUA_STRLIB "${LUA_STRLIB}")
endforeach()
file(WRITE ${CMAKE_BINARY_DIR}/generated/lua/lstrlib.c.new "${LUA_STRLIB}")
configure_file(${CMAKE_BINARY_DIR}/generated/lua/lstrlib.c.new ${CMAKE_BINARY_DIR}/generated/lua/lstrlib.c COPYONLY)
set(LUA_SOURCES ${CMAKE_BINARY_DIR}/generated/lua/lstrlib.c)
foreach(f lapi lcode ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm
          lzio lauxlib lbaselib lmathlib ltablib)
    list(APPEND LUA_SOURCES ${lua_SOURCE_DIR}/src/${f}.c)
endforeach()
set_source_files_properties(${LUA_SOURCES} PROPERTIES LANGUAGE CXX)
add_library(lua51 STATIC ${LUA_SOURCES})
set_target_properties(lua51 PROPERTIES LINKER_LANGUAGE CXX)
target_include_directories(lua51 PUBLIC ${lua_SOURCE_DIR}/src)
if(MSVC)
    target_compile_options(lua51 PRIVATE /W0)
else()
    target_compile_options(lua51 PRIVATE -w)
endif()

# libogg and libvorbis (BSD-3-Clause): the Ogg Vorbis encoder for music tracks that are WAV or MP3 files (src/media.cpp).
# Built from their C sources only (SOURCE_SUBDIR: their own CMakeLists are not used); ogg's config_types.h, which its
# configure step makes, is third_party/ogg/ogg/config_types.h.
FetchContent_Declare(libogg
    URL https://github.com/xiph/ogg/archive/refs/tags/v1.3.5.tar.gz
    URL_HASH SHA256=f6f1b04cfa4e98b70ffe775d5e302d9c6b98541f05159af6de2d6617817ed7d6
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)
FetchContent_Declare(libvorbis
    URL https://github.com/xiph/vorbis/archive/refs/tags/v1.3.7.tar.gz
    URL_HASH SHA256=270c76933d0934e42c5ee0a54a36280e2d87af1de3cc3e584806357e237afd13
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)
# dr_wav and dr_mp3 (public domain or MIT-0): the WAV and MP3 decoders for those tracks (single headers).
FetchContent_Declare(dr_libs
    URL https://github.com/mackron/dr_libs/archive/35b5c392cc15456736c440a68dbe073178bbffe0.tar.gz
    URL_HASH SHA256=d46fa0a831a65b16fcf2b169e6b739c66536437ee78049893788582eb93e39de
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)
FetchContent_MakeAvailable(libogg libvorbis dr_libs)
add_library(ogg_vorbis STATIC ${libogg_SOURCE_DIR}/src/bitwise.c ${libogg_SOURCE_DIR}/src/framing.c
    ${libvorbis_SOURCE_DIR}/lib/analysis.c ${libvorbis_SOURCE_DIR}/lib/bitrate.c ${libvorbis_SOURCE_DIR}/lib/block.c
    ${libvorbis_SOURCE_DIR}/lib/codebook.c ${libvorbis_SOURCE_DIR}/lib/envelope.c ${libvorbis_SOURCE_DIR}/lib/floor0.c
    ${libvorbis_SOURCE_DIR}/lib/floor1.c ${libvorbis_SOURCE_DIR}/lib/info.c ${libvorbis_SOURCE_DIR}/lib/lookup.c
    ${libvorbis_SOURCE_DIR}/lib/lpc.c ${libvorbis_SOURCE_DIR}/lib/lsp.c ${libvorbis_SOURCE_DIR}/lib/mapping0.c
    ${libvorbis_SOURCE_DIR}/lib/mdct.c ${libvorbis_SOURCE_DIR}/lib/psy.c ${libvorbis_SOURCE_DIR}/lib/registry.c
    ${libvorbis_SOURCE_DIR}/lib/res0.c ${libvorbis_SOURCE_DIR}/lib/sharedbook.c ${libvorbis_SOURCE_DIR}/lib/smallft.c
    ${libvorbis_SOURCE_DIR}/lib/synthesis.c ${libvorbis_SOURCE_DIR}/lib/vorbisenc.c ${libvorbis_SOURCE_DIR}/lib/window.c)
target_include_directories(ogg_vorbis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ogg ${libogg_SOURCE_DIR}/include ${libvorbis_SOURCE_DIR}/include
                           PRIVATE ${libvorbis_SOURCE_DIR}/lib)
if(MSVC)
    target_compile_options(ogg_vorbis PRIVATE /W0)
else()
    target_compile_options(ogg_vorbis PRIVATE -w)
    target_link_libraries(ogg_vorbis PRIVATE m)
endif()

# The help pages (website/help/*.html, and old Markdown pages in docs/help until they are made HTML) in the program:
# tools/help_build.py makes generated/help_pages.cpp from them (and checks their links: a broken link stops the build).
# With no Python the program has no pages (Help > Documentation then opens the web pages).
# The parts of the pages about the features of 1.0 (<!-- since 1.0: ... -->) are in the builds that have these features.
include(cmake/features.cmake)
stardraft_features_1_0("${STARDRAFT_VERSION_NAME}" features10)  # (here: STARDRAFT_VERSION_NAME is still what CI gave)
find_package(Python3 COMPONENTS Interpreter)
file(GLOB STARDRAFT_HELP_PAGES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/website/help/*.html ${CMAKE_SOURCE_DIR}/docs/help/*.md)
set(STARDRAFT_HELP_CPP ${CMAKE_BINARY_DIR}/generated/help_pages.cpp)
if(Python3_Interpreter_FOUND)
    add_custom_command(OUTPUT ${STARDRAFT_HELP_CPP}
                       COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/help_build.py --cpp ${STARDRAFT_HELP_CPP} $<$<BOOL:${features10}>:--since-1.0>
                       DEPENDS ${STARDRAFT_HELP_PAGES} ${CMAKE_SOURCE_DIR}/tools/help_build.py ${CMAKE_SOURCE_DIR}/src/data/dat_schema.inc
                       COMMENT "Building the help pages" VERBATIM COMMAND_EXPAND_LISTS)
else()
    message(WARNING "No Python 3: the program is built with no help pages")
    file(WRITE ${STARDRAFT_HELP_CPP} "#include \"stardraft/help.h\"\nnamespace stardraft::help_data {\nconst Page kPages[1] = {};\nconst int kPageCount = 0;\nconst long long kPagesStamp = 0;\n}\n")
endif()

# LangUMS (third_party/langums, MIT, Copyright 2017 Alexander Dzhoganov): the compiler of the dynamic triggers' language
# (src/dynamic_triggers.cpp). Its parser and compiler with small changes (third_party/langums/README.md) and StarDraft's
# own stand-in for libchk (third_party/langums/chk). Warnings off, as for the other third-party code.
add_library(langums STATIC
    third_party/langums/src/parser/parser.cpp
    third_party/langums/src/parser/preprocessor.cpp
    third_party/langums/src/parser/ast_optimizer.cpp
    third_party/langums/src/parser/template_instantiator.cpp
    third_party/langums/src/compiler/compiler.cpp
    third_party/langums/src/compiler/ir.cpp
    third_party/langums/src/compiler/ir_optimizer.cpp
    third_party/langums/src/compiler/register_aliases.cpp
    third_party/langums/src/compiler/registermap_parser.cpp
    third_party/langums/src/compiler/triggerbuilder.cpp)
target_include_directories(langums SYSTEM PUBLIC third_party/langums)  # SYSTEM: no warnings from its headers in StarDraft
if(MSVC)
    target_compile_options(langums PRIVATE /W0 /utf-8 /bigobj)
else()
    target_compile_options(langums PRIVATE -w)
endif()

add_library(stardraft
    ${STARDRAFT_HELP_CPP}
    src/help.cpp
    src/dat_units.cpp
    src/chk.cpp
    src/classic_settings.cpp
    src/classic_triggers.cpp
    src/classic_text.cpp
    src/dynamic_triggers.cpp
    src/dynamic_blocks.cpp
    src/ai_script.cpp
    src/ai_blocks.cpp
    src/portraits.cpp
    src/smacker.cpp
    src/briefing.cpp
    src/msqc.cpp
    src/map_file.cpp
    src/map_protection.cpp
    src/layers.cpp
    src/map_notes.cpp
    src/game_data.cpp
    src/mpq_files.cpp
    src/creep.cpp
    src/mods/cmbw.cpp
    src/mods/cmbw_registry.cpp
    src/mods/cmbw_table_edit.cpp
    src/mods/cmbw_recolor.cpp
    src/mods/terrain_rules.cpp
    src/mods/tile_match.cpp
    src/mods/tile_sets.cpp
    src/mods/tile_join.cpp
    src/tileset.cpp
    src/terrain.cpp
    src/terrain_mirror.cpp
    src/isom.cpp
    src/isom_core.cpp
    src/units.cpp
    src/sprites.cpp
    src/sqlite_table.cpp
    src/bullet_sim.cpp
    src/strings.cpp
    src/locations.cpp
    src/doodads.cpp
    src/bridges.cpp
    src/ramps.cpp
    src/hd_assets.cpp
    src/hd_preview.cpp
    src/png_writer.cpp
    src/previews.cpp
    src/euddraft.cpp
    src/eptrace.cpp
    src/game_watch.cpp
    src/eud_project.cpp
    src/project_build.cpp
    src/dat_edit.cpp
    src/game_mod.cpp src/mod_text.cpp src/anim_file.cpp src/sprite_sheet.cpp src/mod_art.cpp src/mod_files.cpp src/mod_languages.cpp src/mod_campaign.cpp src/mod_changes.cpp src/mission_story.cpp src/mission_choices.cpp src/campaign_values.cpp src/mission_map.cpp src/ui_screen.cpp src/firegraft.cpp src/dat_extended.cpp src/mod_loader.cpp src/mod_plugins.cpp src/iscript.cpp src/iscript_plugin.cpp src/mod_data.cpp src/sfx_list.cpp
    src/dat_checks.cpp
    src/dat_preview.cpp
    src/dat_extras.cpp
    src/wireframes.cpp src/mod_wires.cpp src/mod_interface.cpp
    src/trigger_menus.cpp
    src/trigger_cards.cpp
    src/trigger_text_fx.cpp
    src/drawing.cpp
    src/trigger_timers.cpp
    src/trigger_effects.cpp src/trigger_looks.cpp
    src/triggers.cpp src/triggers_gen.cpp src/triggers_uses.cpp
    src/editor.cpp src/editor_objects.cpp
    src/symmetry_copies.cpp
    src/editor_history.cpp
    src/editor_map_history.cpp
    src/history_walk.cpp
    src/isom_lay.cpp
    src/video_writer.cpp
    src/map_history.cpp
    src/collab.cpp src/collab_links.cpp
    src/editor_selection.cpp
    src/editor_settings.cpp
    src/player_colors.cpp
    src/editor_triggers.cpp
    src/new_map.cpp
    src/project_import.cpp
    src/nrbf.cpp
    src/import_ee2_triggers.cpp
    src/import_ee3_classic.cpp
    src/import_ee3_blocks.cpp
    src/import_ee3_macros.cpp
    src/import_ee3_media.cpp
    src/import_blocks.cpp
    src/media.cpp
    src/webp_image.cpp
    src/effect_picture.cpp src/effect_picture_kit.cpp src/effect_picture_pixels.cpp src/effect_picture_code.cpp
    src/map_gen.cpp
    src/map_gen_image.cpp
    src/terrain_learn.cpp
    src/remix_run.cpp
    src/terrain_gen.cpp
    src/terrain_stamp.cpp
    src/passages.cpp
    src/area_measurement.cpp
    src/pathing.cpp
    src/pathing_regions.cpp
    src/pathing_check.cpp
    src/pathing_nodes.cpp
    src/pathing_fix.cpp
    src/settings.cpp
    src/commands.cpp
    src/process.cpp)
target_include_directories(stardraft PUBLIC include PRIVATE src ${stb_SOURCE_DIR} ${dr_libs_SOURCE_DIR})
# (src/collab.cpp compresses a shared map's welcome with StormLib's own zlib, which the storm library has in it)
set_source_files_properties(src/collab.cpp PROPERTIES INCLUDE_DIRECTORIES ${stormlib_SOURCE_DIR}/src/zlib)
# IsomTerrain (third_party/IsomTerrain, MIT): its IsomApi.h, unchanged, is the isometric terrain core
# (src/isom_core.cpp); its includes find StarDraft's stand-ins for Chkdraft's headers beside it.
target_include_directories(stardraft PRIVATE third_party/IsomTerrain/IsomTerrain)
find_package(Threads REQUIRED)  # std::async; older glibc needs -pthread for it
# Windows gives a program 1 MB of stack: about 18 If blocks in each other (an "else if" chain) filled it. 16 MB, for the
# programs' threads too.
if(MSVC)
    target_link_options(stardraft PUBLIC /STACK:16777216)
endif()
target_link_libraries(stardraft PRIVATE storm casc_static vpx webp_decoder ogg_vorbis lua51 monocypher zstd_static_lib langums PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(stardraft PRIVATE bcrypt mfuuid ole32)  # (src/collab.cpp: BCryptGenRandom; src/video_writer.cpp)
endif()
if(WIN32)  # wide-char paths, as StormLib and CascLib are built on Windows (TCHAR = wchar_t)
    target_compile_definitions(stardraft PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_compile_options(stardraft PRIVATE /W4 /utf-8)
else()
    target_compile_options(stardraft PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
endif()

add_executable(render_map tools/render_map.cpp)
target_link_libraries(render_map PRIVATE stardraft)

add_executable(terrain_check tools/probes/terrain_check.cpp)
target_link_libraries(terrain_check PRIVATE stardraft)

add_executable(doodad_needs tools/probes/doodad_needs.cpp)  # the doodads of a folder of maps that do not fit the ground under them (doodadFits)
target_link_libraries(doodad_needs PRIVATE stardraft)

add_executable(chk_sections tools/probes/chk_sections.cpp)  # the scenario.chk sections of a map, or the differences of two maps
target_link_libraries(chk_sections PRIVATE stardraft)
add_executable(protection_scan tools/probes/protection_scan.cpp)  # the protected maps in folders and why (map_protection.h)
target_link_libraries(protection_scan PRIVATE stardraft)
add_executable(game_file tools/probes/game_file.cpp)  # lists the game's files and copies one out of the game
target_link_libraries(game_file PRIVATE stardraft)
add_executable(chk_raw tools/probes/chk_raw.cpp)  # the scenario.chk of each locale and its raw section headers (map protection checks)
target_link_libraries(chk_raw PRIVATE stardraft storm)
if(WIN32)
    target_compile_definitions(chk_raw PRIVATE UNICODE _UNICODE)
endif()

add_executable(isom_test tools/tests/isom_test.cpp)
target_link_libraries(isom_test PRIVATE stardraft)

add_executable(terrain_mirror_test tools/tests/terrain_mirror_test.cpp)
target_link_libraries(terrain_mirror_test PRIVATE stardraft)
# The isometric terrain core against StarEdit: IsomTerrain's reference brush tests (needs the game data).
add_executable(isomterrain_test tools/tests/isomterrain_test.cpp)
target_include_directories(isomterrain_test PRIVATE third_party/IsomTerrain/IsomTerrain)
target_link_libraries(isomterrain_test PRIVATE stardraft)

add_executable(area_measurement_test tools/tests/area_measurement_test.cpp)
target_link_libraries(area_measurement_test PRIVATE stardraft)

add_executable(unit_test tools/tests/unit_test.cpp)
target_link_libraries(unit_test PRIVATE stardraft)

add_executable(hd_test tools/tests/hd_test.cpp)
target_link_libraries(hd_test PRIVATE stardraft)

add_executable(editor_test tools/tests/editor_test.cpp)
target_link_libraries(editor_test PRIVATE stardraft)
add_executable(import_test tools/tests/import_test.cpp)  # File > Import a project: EUD Editor 3 and 2, euddraft
target_link_libraries(import_test PRIVATE stardraft)
add_executable(import_ee2_test tools/tests/import_ee2_test.cpp)  # EUD Editor 2's trigger editor to epScript
target_link_libraries(import_ee2_test PRIVATE stardraft)
add_executable(import_ee3_classic_test tools/tests/import_ee3_classic_test.cpp)  # EUD Editor 3's classic triggers to epScript
target_link_libraries(import_ee3_classic_test PRIVATE stardraft)
add_executable(import_ee3_blocks_test tools/tests/import_ee3_blocks_test.cpp)  # EUD Editor 3's block scripts to code
target_link_libraries(import_ee3_blocks_test PRIVATE stardraft)
add_executable(import_ee3_macros_test tools/tests/import_ee3_macros_test.cpp)  # EUD Editor 3's Lua macros
target_link_libraries(import_ee3_macros_test PRIVATE stardraft)
add_executable(import_blocks_test tools/tests/import_blocks_test.cpp)  # imported conditions and actions as blocks
target_link_libraries(import_blocks_test PRIVATE stardraft)
add_executable(import_ee3_media_test tools/tests/import_ee3_media_test.cpp)  # EUD Editor 3's dot images and BGM player
target_link_libraries(import_ee3_media_test PRIVATE stardraft)
add_executable(nrbf_roundtrip_test tools/tests/nrbf_roundtrip_test.cpp)  # reads an NRBF (.e3s) file and prints its leaves
target_link_libraries(nrbf_roundtrip_test PRIVATE stardraft)
add_executable(media_test tools/tests/media_test.cpp)  # the project's music tracks and dot images (media.h)
target_link_libraries(media_test PRIVATE stardraft)
add_executable(effect_picture_test tools/tests/effect_picture_test.cpp)  # pictures made of effects (effect_picture.h)
target_link_libraries(effect_picture_test PRIVATE stardraft)
add_executable(unit_looks_test tools/tests/unit_looks_test.cpp)  # units that show any frame in any color (trigger_looks.h)
target_link_libraries(unit_looks_test PRIVATE stardraft)
target_compile_definitions(media_test PRIVATE STARDRAFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

add_executable(symmetry_copies_test tools/tests/symmetry_copies_test.cpp)
target_link_libraries(symmetry_copies_test PRIVATE stardraft)
add_executable(symmetry_editor_test tools/tests/symmetry_editor_test.cpp)
target_link_libraries(symmetry_editor_test PRIVATE stardraft)
add_executable(cmbw_test tools/plugins/cmbw/tests/cmbw_test.cpp)  # Cosmonarchy maps: learned tile terrains, the brush, CRIG words, races
target_link_libraries(cmbw_test PRIVATE stardraft)

add_executable(sqlite_table_test tools/tests/sqlite_table_test.cpp)  # the reader of SQLite files (a mod's game.db)
target_link_libraries(sqlite_table_test PRIVATE stardraft)
target_include_directories(sqlite_table_test PRIVATE src)
add_executable(unit_picture_test tools/tests/unit_picture_test.cpp)  # units without a picture
target_link_libraries(unit_picture_test PRIVATE stardraft)

add_executable(strings_test tools/tests/strings_test.cpp)  # the map string table's editor: moves renumber every use
target_link_libraries(strings_test PRIVATE stardraft)

add_executable(classic_text_test tools/tests/classic_text_test.cpp)  # classic triggers as SCMDraft's text: write, read, errors
target_link_libraries(classic_text_test PRIVATE stardraft)

add_executable(classic_trigger_test tools/tests/classic_trigger_test.cpp)
target_link_libraries(classic_trigger_test PRIVATE stardraft storm)  # storm: reading the protected maps euddraft writes

add_executable(dynamic_triggers_test tools/tests/dynamic_triggers_test.cpp)  # dynamic triggers: LangUMS programs against a map
target_link_libraries(dynamic_triggers_test PRIVATE stardraft)
target_compile_definitions(dynamic_triggers_test PRIVATE STARDRAFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_executable(dynamic_blocks_test tools/tests/dynamic_blocks_test.cpp)  # dynamic triggers' blocks: file, text, build, errors on blocks
target_link_libraries(dynamic_blocks_test PRIVATE stardraft)
target_compile_definitions(dynamic_blocks_test PRIVATE STARDRAFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_executable(ai_script_test tools/tests/ai_script_test.cpp)
target_link_libraries(ai_script_test PRIVATE stardraft)

add_executable(new_map_test tools/tests/new_map_test.cpp)
target_link_libraries(new_map_test PRIVATE stardraft)

add_executable(paint_stress tools/paint_stress.cpp)
target_link_libraries(paint_stress PRIVATE stardraft)
add_executable(terrain_sim tools/terrain_sim.cpp)  # hard terrain edits, each checked, also against the mapper's rules
target_link_libraries(terrain_sim PRIVATE stardraft)
add_executable(save_check tools/tests/save_check.cpp)
target_link_libraries(save_check PRIVATE stardraft)

add_executable(bridge_test tools/tests/bridge_test.cpp)  # the Bridge tool: drags across the example maps' rivers
target_link_libraries(bridge_test PRIVATE stardraft)
add_executable(ramp_test tools/tests/ramp_test.cpp)  # the Ramp brush: strokes along the example maps' cliffs
target_link_libraries(ramp_test PRIVATE stardraft)

add_executable(layers_test tools/tests/layers_test.cpp)  # map layers: the file, moves, merges, flattening
target_link_libraries(layers_test PRIVATE stardraft)
add_executable(map_notes_test tools/tests/map_notes_test.cpp)  # map notes: the file, the eraser, fills, undo, resizing
target_link_libraries(map_notes_test PRIVATE stardraft)
add_executable(dock_layout_test tools/tests/dock_layout_test.cpp)  # the Map workspace's panels: moves, the settings' text
target_include_directories(dock_layout_test PRIVATE apps/editor/core)

add_executable(map_history_test tools/tests/map_history_test.cpp)  # the map's history: random edits, back and forward, saved and opened
target_link_libraries(map_history_test PRIVATE stardraft zstd_static_lib)


add_executable(tools_test tools/tests/tools_test.cpp)
target_link_libraries(tools_test PRIVATE stardraft)

add_executable(gen_test tools/tests/gen_test.cpp)
target_link_libraries(gen_test PRIVATE stardraft)
add_executable(melee_gen_test tools/tests/melee_gen_test.cpp)  # the Melee map generator: layouts, pins, maps against the corpus numbers
target_link_libraries(melee_gen_test PRIVATE stardraft)
add_executable(learned_gen_test tools/tests/learned_gen_test.cpp)  # learned terrain: tile rules from maps, the wave function collapse fill
target_link_libraries(learned_gen_test PRIVATE stardraft)
# The Cosmonarchy BW probes that make src/mods/cmbw_isom.inc, cmbw_isom_pieces.inc and cmbw_neighbors.inc from the
# mod's maps (docs/dev/cmbw-update.md). -Dcmbw_probes=ON builds them.
option(cmbw_probes "Build the Cosmonarchy BW probes (tools/plugins/cmbw/probes)" OFF)
if(cmbw_probes)
    add_executable(cmbw_isom_learn tools/plugins/cmbw/probes/cmbw_isom_learn.cpp)  # isometric rules for a mod's new tile groups, from its maps
    target_link_libraries(cmbw_isom_learn PRIVATE stardraft)
    add_executable(cmbw_neighbors tools/plugins/cmbw/probes/cmbw_neighbors.cpp)  # which wall variants stand beside each other on the maps
    target_link_libraries(cmbw_neighbors PRIVATE stardraft)
endif()
add_executable(scmdbr_probe tools/probes/scmdbr_probe.cpp)  # what an SCMDraft brush file (.scmdbrh) holds
target_link_libraries(scmdbr_probe PRIVATE storm)
if(WIN32)
    target_compile_definitions(scmdbr_probe PRIVATE UNICODE _UNICODE)
endif()
add_executable(euddraft_tool tools/euddraft_tool.cpp)
target_link_libraries(euddraft_tool PRIVATE stardraft)
add_executable(trigger_test tools/tests/trigger_test.cpp)
target_link_libraries(trigger_test PRIVATE stardraft)
target_compile_definitions(trigger_test PRIVATE STARDRAFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# The map view's preview rules of .dat edits (no game data needed).
add_executable(dat_preview_test tools/tests/dat_preview_test.cpp)
target_link_libraries(dat_preview_test PRIVATE stardraft)

# A StarCraft: Remastered mod's folder: open, save, export (no game data needed).
add_executable(game_mod_test tools/tests/game_mod_test.cpp)
target_link_libraries(game_mod_test PRIVATE stardraft)
add_executable(anim_file_test tools/tests/anim_file_test.cpp)
target_link_libraries(anim_file_test PRIVATE stardraft)
add_executable(mod_wires_test tools/tests/mod_wires_test.cpp)
target_link_libraries(mod_wires_test PRIVATE stardraft)
add_executable(mod_interface_test tools/tests/mod_interface_test.cpp)
target_link_libraries(mod_interface_test PRIVATE stardraft)
add_executable(iscript_test tools/tests/iscript_test.cpp)
target_link_libraries(iscript_test PRIVATE stardraft)
add_executable(mod_files_test tools/tests/mod_files_test.cpp)
target_link_libraries(mod_files_test PRIVATE stardraft)
# Reads a whole mod with all readers, to see what StarDraft 2 does not take: mod_check <mod folder> <StarCraft folder>
add_executable(mod_check EXCLUDE_FROM_ALL tools/mod_check.cpp)
target_link_libraries(mod_check PRIVATE stardraft)
if(MSVC)
    target_compile_options(mod_check PRIVATE /EHa)
endif()
add_executable(firegraft_test tools/tests/firegraft_test.cpp)
target_link_libraries(firegraft_test PRIVATE stardraft)
add_executable(ui_screen_test tools/tests/ui_screen_test.cpp)
target_link_libraries(ui_screen_test PRIVATE stardraft)
add_executable(mission_choices_test tools/tests/mission_choices_test.cpp)
target_link_libraries(mission_choices_test PRIVATE stardraft)
add_executable(campaign_values_test tools/tests/campaign_values_test.cpp)
target_link_libraries(campaign_values_test PRIVATE stardraft)
add_executable(mission_story_test tools/tests/mission_story_test.cpp)
target_link_libraries(mission_story_test PRIVATE stardraft)
add_executable(mod_languages_test tools/tests/mod_languages_test.cpp)
target_link_libraries(mod_languages_test PRIVATE stardraft)
add_executable(mod_changes_test tools/tests/mod_changes_test.cpp)
target_link_libraries(mod_changes_test PRIVATE stardraft)
add_executable(sfx_list_test tools/tests/sfx_list_test.cpp)
target_link_libraries(sfx_list_test PRIVATE stardraft)

add_executable(dat_test tools/tests/dat_test.cpp)
target_link_libraries(dat_test PRIVATE stardraft storm)  # storm: reading the protected maps euddraft writes

add_executable(portrait_test tools/tests/portrait_test.cpp)
target_include_directories(portrait_test PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(portrait_test PRIVATE stardraft)

add_executable(briefing_test tools/tests/briefing_test.cpp)
target_link_libraries(briefing_test PRIVATE stardraft)

add_executable(pathing_test tools/tests/pathing_test.cpp)
target_link_libraries(pathing_test PRIVATE stardraft)

add_executable(pathing_regions_test tools/tests/pathing_regions_test.cpp)
target_link_libraries(pathing_regions_test PRIVATE stardraft)

add_executable(formats_test tools/tests/formats_test.cpp)  # StarDraft's own files: the samples of each release open
target_link_libraries(formats_test PRIVATE stardraft)
target_compile_definitions(formats_test PRIVATE STARDRAFT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_executable(settings_test tools/tests/settings_test.cpp)
target_link_libraries(settings_test PRIVATE stardraft)
add_executable(commands_test tools/tests/commands_test.cpp)
target_link_libraries(commands_test PRIVATE stardraft)
add_executable(creep_test tools/tests/creep_test.cpp)
target_link_libraries(creep_test PRIVATE stardraft)
add_executable(ui_lang_test tools/tests/ui_lang_test.cpp apps/editor/res/lang/ko.cpp apps/editor/res/lang/es.cpp apps/editor/res/lang/ru.cpp apps/editor/res/lang/zh.cpp
               apps/editor/res/lang/fr.cpp apps/editor/res/lang/pt.cpp apps/editor/res/lang/de.cpp)  # the editor's translation tables: messages with values
add_executable(help_test tools/tests/help_test.cpp)
target_link_libraries(help_test PRIVATE stardraft)

# Experimental (branch experimental-simulation): the simulation of mining and combat (docs/dev/SIMULATION.md), which
# Edit > Tools > Simulate (sdl_simulation.inc) and the command line's simulate-* commands run, and its test against the
# reference results.
add_library(stardraft_sim STATIC tools/sim/engine.cpp tools/sim/data.cpp tools/sim/mining.cpp tools/sim/combat.cpp
    tools/sim/rules.cpp tools/sim/proximity.cpp tools/sim/orders.cpp
    tools/sim/movement.cpp tools/sim/creep.cpp)
target_include_directories(stardraft_sim PUBLIC tools/sim PRIVATE ${CMAKE_BINARY_DIR}/generated)
# (tools/sim/rules.ini, the game's rules that no data file holds, built into the program as a string)
file(READ ${CMAKE_SOURCE_DIR}/tools/sim/rules.ini STARDRAFT_SIM_RULES)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/sim_rules_ini.inc
     CONTENT "R\"rules(${STARDRAFT_SIM_RULES})rules\"\n" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tools/sim/rules.ini)
target_link_libraries(stardraft_sim PUBLIC stardraft)
add_executable(sim_test tools/tests/sim_test.cpp)
target_link_libraries(sim_test PRIVATE stardraft_sim)
# The simulation bar's engine: mining and rush distance on the Map Simulation engine (third_party/map-simulation, MIT),
# combat on stardraft_sim (tools/map_lab/bar_sim.h).
add_subdirectory(tools/map_lab)
add_executable(mining_workbench_test tools/tests/mining_workbench_test.cpp)
target_link_libraries(mining_workbench_test PRIVATE stardraft_map_lab)

# The editor without a window, for scripts and agents (docs/dev/CLI.md). It needs no GPU and no SDL.
add_executable(stardraft_cli apps/cli/main.cpp apps/cli/mcp_system.cpp apps/cli/pathing_repair.cpp apps/common/build_stamp.cpp $<$<BOOL:${WIN32}>:apps/common/install_win32.cpp>)
set_target_properties(stardraft_cli PROPERTIES OUTPUT_NAME stardraft-cli)
target_include_directories(stardraft_cli PRIVATE src apps/common)
target_link_libraries(stardraft_cli PRIVATE stardraft)
# simulate-mining, simulate-combat (apps/cli/simulate.inc; experimental)
target_compile_definitions(stardraft_cli PRIVATE STARDRAFT_SIMULATION)
target_link_libraries(stardraft_cli PRIVATE stardraft_sim stardraft_map_lab)
if(MSVC)
    target_compile_options(stardraft_cli PRIVATE /W4 /utf-8)
    target_link_options(stardraft_cli PRIVATE /ENTRY:wmainCRTStartup)
endif()

# --- GPU renderer (SDL3 GPU API) -------------------------------------------------------------
# Direct3D 12 on Windows (Vulkan when asked: STARDRAFT_GPU_DRIVER=vulkan), Vulkan on Linux, Metal on macOS. Off: the
# library and its tests build without SDL3.
option(STARDRAFT_RENDERER "Build the GPU renderer (SDL3) and its tools" ON)
# A label in the main window's title after the version (a local preview build: "CMBW-Preview"); empty: none.
set(STARDRAFT_TITLE_TAG "" CACHE STRING "A label in the main window's title (a preview build's)")
option(STARDRAFT_IMMERSIVE "Immersive mode (Program options; off: no option, and it cannot be unlocked)" ON)
if(STARDRAFT_RENDERER)
    option(STARDRAFT_SDL_DEBUG_IME "SDL logs the input method's calls on macOS (cmake/patch_sdl.cmake)" OFF)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    # (the script's hash is in the command: a changed script runs again on SDL's source)
    file(SHA256 ${CMAKE_SOURCE_DIR}/cmake/patch_sdl.cmake STARDRAFT_SDL_PATCH_HASH)
    FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-3.4.18.tar.gz
        URL_HASH SHA256=c4b08b950bd29d83caae0ab8d884298d27046a9d30700fb42841c50992665c90
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        PATCH_COMMAND ${CMAKE_COMMAND} -DDEBUG_IME=${STARDRAFT_SDL_DEBUG_IME} -DPATCH_HASH=${STARDRAFT_SDL_PATCH_HASH} -P ${CMAKE_SOURCE_DIR}/cmake/patch_sdl.cmake  # (macOS: Hanja; Windows: WARP; see the script)
    )
    FetchContent_MakeAvailable(SDL3)
    if(UNIX AND NOT APPLE)
        add_executable(sdl_wakeup_test tools/tests/sdl_wakeup_test.cpp)  # (the change to SDL on X11; needs a display)
        target_link_libraries(sdl_wakeup_test PRIVATE SDL3::SDL3-static ${CMAKE_DL_LIBS})
    endif()

    # Shaders: SPIR-V and MSL are made once by tools/gen_shaders.py into shaders/gen/ (in git). On Windows the build
    # also makes DXIL: HLSL -> DXIL with dxc from the Windows SDK, embedded as byte-array headers.
    set(STARDRAFT_SHADER_HEADERS)
    if(WIN32)
        file(GLOB STARDRAFT_DXC_CANDIDATES "C:/Program Files (x86)/Windows Kits/10/bin/*/x64/dxc.exe")
        list(SORT STARDRAFT_DXC_CANDIDATES COMPARE NATURAL ORDER DESCENDING)
        find_program(STARDRAFT_DXC NAMES dxc HINTS ${STARDRAFT_DXC_CANDIDATES})
        if(NOT STARDRAFT_DXC AND STARDRAFT_DXC_CANDIDATES)
            list(GET STARDRAFT_DXC_CANDIDATES 0 STARDRAFT_DXC)
        endif()
        if(NOT STARDRAFT_DXC)
            message(FATAL_ERROR "dxc (DirectX shader compiler) not found; install the Windows SDK")
        endif()
        set(STARDRAFT_SHADER_OUT ${CMAKE_BINARY_DIR}/generated/shaders)
        foreach(name terrain sprite solid downsample palette recolor)  # (recolor: Direct3D 12 only, not in tools/gen_shaders.py)
            foreach(stage vs ps)
                if(stage STREQUAL "vs")
                    set(profile vs_6_0)
                    set(entry VSMain)
                else()
                    set(profile ps_6_0)
                    set(entry PSMain)
                endif()
                set(out ${STARDRAFT_SHADER_OUT}/${name}_${stage}.h)
                add_custom_command(
                    OUTPUT ${out}
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${STARDRAFT_SHADER_OUT}
                    COMMAND ${STARDRAFT_DXC} -nologo -T ${profile} -E ${entry} -Vn g_${name}_${stage} -Fh ${out} ${CMAKE_SOURCE_DIR}/shaders/${name}.hlsl
                    DEPENDS ${CMAKE_SOURCE_DIR}/shaders/${name}.hlsl
                    COMMENT "dxc ${name}.hlsl (${stage})")
                list(APPEND STARDRAFT_SHADER_HEADERS ${out})
            endforeach()
        endforeach()
    endif()

    add_library(stardraft_render src/render/renderer.cpp ${STARDRAFT_SHADER_HEADERS})
    target_include_directories(stardraft_render PUBLIC include PRIVATE ${CMAKE_BINARY_DIR}/generated ${CMAKE_SOURCE_DIR}/shaders ${stb_SOURCE_DIR})
    target_link_libraries(stardraft_render PUBLIC stardraft SDL3::SDL3-static)
    if(WIN32)
        target_compile_definitions(stardraft_render PRIVATE STARDRAFT_SHADERS_DXIL)
        target_sources(stardraft_render PRIVATE src/render/d3d12_probe.cpp)  # (Automatic: Direct3D 12 first on cards of feature level 12_0)
    endif()
    if(MSVC)
        target_compile_options(stardraft_render PRIVATE /W4 /utf-8)
    endif()

    add_executable(render_bench tools/render_bench.cpp)
    target_link_libraries(render_bench PRIVATE stardraft_render)

    add_executable(terrain_render_test tools/tests/terrain_render_test.cpp)
    target_link_libraries(terrain_render_test PRIVATE stardraft_render)

    add_executable(shadow_test tools/tests/shadow_test.cpp)
    target_link_libraries(shadow_test PRIVATE stardraft_render)

    add_executable(render_smoke_test tools/tests/render_smoke_test.cpp)
    target_link_libraries(render_smoke_test PRIVATE stardraft_render)
endif()

# --- What the shells ask of the system (apps/common): HTTPS, dialogs (Windows), crash reports, updates -------
if(WIN32)
    add_library(stardraft_platform STATIC apps/common/http_win32.cpp apps/common/crash_win32.cpp apps/common/crash_report.cpp apps/common/update_win32.cpp apps/common/install_win32.cpp apps/common/file_types_win32.cpp apps/common/instance_win32.cpp apps/common/websocket_win32.cpp)
    target_link_libraries(stardraft_platform PUBLIC stardraft winhttp comdlg32 ole32 dbghelp advapi32 shell32)
    # (update_win32.cpp unpacks the release's zip with StormLib's own zlib: no tar.exe)
    target_include_directories(stardraft_platform PRIVATE ${stormlib_SOURCE_DIR}/src/zlib)
else()
    add_library(stardraft_platform STATIC apps/common/http_curl.cpp apps/common/crash_report.cpp apps/common/crash_posix.cpp apps/common/update_posix.cpp)
    target_link_libraries(stardraft_platform PUBLIC stardraft)
    if(APPLE)  # (shared maps: NSURLSession's WebSocket client, with ARC)
        target_sources(stardraft_platform PRIVATE apps/common/websocket_mac.mm)
        set_source_files_properties(apps/common/websocket_mac.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
        target_link_libraries(stardraft_platform PUBLIC "-framework Foundation")
    else()  # (shared maps: a socket of the system and the system's libssl, loaded at run time: websocket_posix.cpp)
        target_sources(stardraft_platform PRIVATE apps/common/websocket_posix.cpp)
    endif()
endif()
if(UNIX AND NOT APPLE)  # Linux and the BSDs: the XDG folders, the desktop portal, notifications, recently used files,
    # one program for all maps (a socket); the crash handler's dladdr (crash_posix.cpp, above)
    target_sources(stardraft_platform PRIVATE apps/common/desktop_xdg.cpp)
    find_package(Threads REQUIRED)
    target_link_libraries(stardraft_platform PUBLIC Threads::Threads)
    target_link_libraries(stardraft_platform PUBLIC ${CMAKE_DL_LIBS})  # (libdbus-1 is loaded at run time)
endif()
target_include_directories(stardraft_platform PUBLIC apps/common)
# A request by hand (needs the network, so GitHub does not run it): http_get <url> [<file>]
add_executable(http_get tools/http_get.cpp)
target_link_libraries(http_get PRIVATE stardraft_platform)
add_executable(platform_test tools/tests/platform_test.cpp)
# Shared maps: two programs through a relay (needs Node and the game's files; not run by GitHub): collab_test <relay.mjs>
add_executable(collab_test tools/tests/collab_test.cpp)
target_link_libraries(collab_test PRIVATE stardraft_platform)
# A scripted second person in a shared map, for demo videos (tools/collab_demo_peer.cpp): collab_demo_peer <StarCraft folder> <script> --clipboard
add_executable(collab_demo_peer tools/collab_demo_peer.cpp)
target_link_libraries(collab_demo_peer PRIVATE stardraft_platform)
# The WebSocket client: the protocol's parts with no network; with a relay's address, this system's client through it
# (CI's Linux job starts relay.mjs): websocket_test [<relay address>]
add_executable(websocket_test tools/tests/websocket_test.cpp)
target_link_libraries(websocket_test PRIVATE stardraft_platform)
target_link_libraries(platform_test PRIVATE stardraft_platform)

# --- A map's picture without a window or a GPU (apps/quicklook/map_preview.cpp): the minimap's colors, the units and the
# start locations. The macOS Quick Look extensions and the editor's Spotlight entries use it; on every system the
# editor's --check preview draws it and map_preview_test tests it (no game data needed).
add_library(stardraft_map_preview STATIC apps/quicklook/map_preview.cpp)
target_include_directories(stardraft_map_preview PUBLIC apps/quicklook apps/common)
target_link_libraries(stardraft_map_preview PUBLIC stardraft)
add_executable(map_preview_test tools/tests/map_preview_test.cpp)
target_link_libraries(map_preview_test PRIVATE stardraft_map_preview)
if(MSVC)
    target_compile_options(stardraft_map_preview PRIVATE /W4 /utf-8)
    target_compile_options(map_preview_test PRIVATE /W4 /utf-8)
endif()

# --- The control kit (apps/kit): the editor's widgets as views on a Canvas (apps/common/canvas.h, view.h), on every
# system. Each widget is its own .cpp; kit_test drives them without a window.
file(GLOB STARDRAFT_KIT_SOURCES CONFIGURE_DEPENDS apps/kit/*.cpp)
add_library(stardraft_kit STATIC ${STARDRAFT_KIT_SOURCES})
target_include_directories(stardraft_kit PUBLIC apps/common apps/kit)
# The editor's portable core (apps/editor/core/core.inc) compiled with no Win32 headers: the ratchet that keeps it
# portable (research/ports/MAC-BUILD-PLAN.md). Nothing to run; building it is the check.
add_library(editor_core_check OBJECT apps/editor/core/core_check.cpp)
target_include_directories(editor_core_check PRIVATE apps/common apps/kit apps/quicklook include src)
if(APPLE)  # (Linux and Windows make the check. Beside main_sdl.cpp it needs more memory than GitHub's macOS machines have (7 GB): the build took 2.5 hours)
    set_target_properties(editor_core_check PROPERTIES EXCLUDE_FROM_ALL ON)
endif()
if(NOT MSVC)  # (the core's files are included alone here: what only the full editor uses is unused)
    target_compile_options(editor_core_check PRIVATE -Wno-unused-function -Wno-unused-variable)
else()
    target_compile_options(editor_core_check PRIVATE /bigobj)  # (the whole core in one file: more sections than the default allows)
endif()
file(GLOB STARDRAFT_KIT_TESTS CONFIGURE_DEPENDS tools/tests/kit/*.cpp)
add_executable(kit_test tools/tests/kit_test.cpp ${STARDRAFT_KIT_TESTS})
target_include_directories(kit_test PRIVATE tools/tests)
target_link_libraries(kit_test PRIVATE stardraft_kit)
if(MSVC)  # (the sources are UTF-8: Korean and Chinese in tests and texts)
    target_compile_options(stardraft_kit PRIVATE /utf-8)
    target_compile_options(kit_test PRIVATE /utf-8)
endif()

# --- The build's commit and the issues token -----------------------------------------------------------------
# Crash reports: the commit, and the token that sends them to GitHub as issues (CI gives it; see core/releases.inc).
# The commit: each build writes it into generated/build_info.h (cmake/build_info.cmake), so a build after a new
# commit names that commit with no configure step. Only apps/common/build_stamp.cpp reads it, and only
# apps/editor/build_time.cpp has the build's time (__DATE__, __TIME__): main_sdl.cpp and the CLI's main.cpp stay the
# same after a commit, so a compiler cache keeps them. build_time.cpp compiles again after a new commit and when a file
# of apps/editor changes: it includes generated/build_time.h, an empty file that this step touches then (OBJECT_DEPENDS:
# Visual Studio's projects do not use it for a .cpp file).
set(STARDRAFT_BUILD_INFO ${CMAKE_BINARY_DIR}/generated/build_info.h)
file(GLOB_RECURSE editorSources CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/apps/editor/*.cpp ${CMAKE_SOURCE_DIR}/apps/editor/*.inc ${CMAKE_SOURCE_DIR}/apps/editor/*.h)
list(FILTER editorSources EXCLUDE REGEX "/build_time\\.cpp$")
set(STARDRAFT_BUILD_TIME ${CMAKE_BINARY_DIR}/generated/build_time.h)
add_custom_command(OUTPUT ${STARDRAFT_BUILD_TIME} COMMAND ${CMAKE_COMMAND} -E touch ${STARDRAFT_BUILD_TIME}
                   DEPENDS ${STARDRAFT_BUILD_INFO} ${editorSources} VERBATIM)
add_custom_target(stardraft_build_info COMMAND ${CMAKE_COMMAND} -DSTARDRAFT_SOURCE_DIR=${CMAKE_SOURCE_DIR}
                  -DSTARDRAFT_BUILD_INFO=${STARDRAFT_BUILD_INFO} -P ${CMAKE_SOURCE_DIR}/cmake/build_info.cmake
                  BYPRODUCTS ${STARDRAFT_BUILD_INFO} VERBATIM)  # Ninja reads the header again after the step
# CI gives it in the environment; a build made here reads .issues-token in the repository's root (not in git).
# Empty: reports and feedback stay on disk until a build with a token starts.
set(STARDRAFT_ISSUES_TOKEN "$ENV{STARDRAFT_ISSUES_TOKEN}")
if(NOT STARDRAFT_ISSUES_TOKEN AND EXISTS ${CMAKE_SOURCE_DIR}/.issues-token)
    file(STRINGS ${CMAKE_SOURCE_DIR}/.issues-token STARDRAFT_ISSUES_TOKEN LIMIT_COUNT 1)
    string(REGEX REPLACE "^ï»¿" "" STARDRAFT_ISSUES_TOKEN "${STARDRAFT_ISSUES_TOKEN}")  # Notepad's UTF-8 mark
    string(STRIP "${STARDRAFT_ISSUES_TOKEN}" STARDRAFT_ISSUES_TOKEN)
    if(STARDRAFT_ISSUES_TOKEN)
        message(STATUS "StarDraft: the issues token from .issues-token is built in")
    endif()
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/.issues-token)

# --- Dear ImGui, the program's fonts and the kit on SDL: the editor (below) and stardraft-next use them --------------
# They build with the renderer: the SDL program is the editor on every system.
if(STARDRAFT_RENDERER)
    FetchContent_Declare(imgui
        URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9b.tar.gz
        URL_HASH SHA256=21d8a0a565e85dce943e375db00812c2f3f0ab21f3f0f7964e364a63422d7f99
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(imgui)  # (no CMakeLists of its own: only fetched)
    add_library(imgui STATIC ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
                ${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlgpu3.cpp)
    target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    # Characters past U+FFFF (emoji, rare Chinese characters) are glyphs of the fonts, not the replacement mark.
    target_compile_definitions(imgui PUBLIC IMGUI_USE_WCHAR32)
    target_link_libraries(imgui PUBLIC SDL3::SDL3-static)
    # The fonts (SIL Open Font License, third_party/fonts, NOTICE.md): Noto Sans for Latin, Korean and Chinese, put beside
    # the programs (fonts/), so every system shows the same text. The editor on Windows uses the system's fonts (Segoe UI,
    # Malgun Gothic, Microsoft YaHei): StarDraft 2.exe has only Noto Sans in it, for when Segoe UI is not there.
    set(STARDRAFT_FONT_FILES ${CMAKE_SOURCE_DIR}/third_party/fonts/NotoSans-Regular.ttf
                             ${CMAKE_SOURCE_DIR}/third_party/fonts/NotoSansKR-Regular.otf
                             ${CMAKE_SOURCE_DIR}/third_party/fonts/NotoSansSC-Regular.otf)
    # (40, 48 and 64: the large icons at a high scale, as the Start page's cards at scale 2 on a Retina display)
    set(STARDRAFT_ATLASES ${CMAKE_SOURCE_DIR}/apps/editor/res/atlas-16.png ${CMAKE_SOURCE_DIR}/apps/editor/res/atlas-20.png
                          ${CMAKE_SOURCE_DIR}/apps/editor/res/atlas-24.png ${CMAKE_SOURCE_DIR}/apps/editor/res/atlas-32.png
                          ${CMAKE_SOURCE_DIR}/apps/editor/res/atlas-40.png ${CMAKE_SOURCE_DIR}/apps/editor/res/atlas-48.png
                          ${CMAKE_SOURCE_DIR}/apps/editor/res/atlas-64.png)

    # litehtml: lays out the HTML view's pages (apps/editor/core/html_view.cpp: the release notes). BSD-3-Clause; its
    # HTML parser Gumbo (in its sources) is Apache-2.0 (NOTICE.md). Pinned at v0.10.
    FetchContent_Declare(litehtml
        URL https://github.com/litehtml/litehtml/archive/9bc84b8b8d15a4e50f18b327aa30955048b441c2.tar.gz
        URL_HASH SHA256=ff09151e75079bad74cb4f1dc5411e4cbc39452a9e86834df7c56289833dc53f
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)  # v0.10
    set(LITEHTML_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(litehtml)

    # The kit on SDL (apps/kit_sdl): SDL windows and a Dear ImGui canvas for the kit's views; kit_demo shows them.
    add_library(stardraft_kit_sdl STATIC apps/kit_sdl/canvas_imgui.cpp apps/kit_sdl/skin.cpp apps/kit_sdl/sdl_host.cpp)
    target_include_directories(stardraft_kit_sdl PUBLIC apps/kit_sdl PRIVATE ${stb_SOURCE_DIR})
    target_link_libraries(stardraft_kit_sdl PUBLIC stardraft_kit imgui SDL3::SDL3-static)
endif()

# The version name that the editors say: a release build gets it from its tag (-DSTARDRAFT_VERSION_NAME=0.5.0.1, see
# .github/workflows/build.yml); other builds say the newest release tag before their commit (v0.8.2: "0.8.2"), or the
# newest release tag of the checkout, else "dev". A CI build that is not a release's (GitHub Actions: master's builds,
# the test and pre-release builds) says so: the newest release tag on GitHub, its branch and "ci" (0.9.2-master-ci);
# CI's shallow checkout has no tags, so they come from GitHub (git ls-remote).
# A public build: a release's (CI gives its version name, -DSTARDRAFT_VERSION_NAME); the others are not (built here,
# master's builds, the hidden test build). The features of 1.0 (features10 above, core/ids.inc features10) are in a public
# build from version 1.0, and in each build that is not public.
if(STARDRAFT_VERSION_NAME)
    set(publicBuild 1)
else()
    set(publicBuild 0)
endif()
if(features10)
    set(editorThemes dominion templar swarm)  # (the themed looks, tools/themes: a build without them does not have their files)
else()
    set(editorThemes "")
endif()
# Collaborative editing (File > Collaborative editing, sdl_collab.inc): two feature flags, so a release can ship it
# before it is offered. STARDRAFT_COLLAB (on): the feature is in the program: stardraft:// invite links are registered
# (Windows; macOS's Info.plist URL type) and open the session, so a user of the build can be invited. Off: none of it.
# Its entry points (the File menu's items, the Invite button, Join session on the Start page, the Collaboration tab in
# Program options, View > Collaborators on the minimap) are in every build that has it (core/ids.inc collabUi, TRD-13).
option(STARDRAFT_COLLAB "Collaborative editing (off: the feature is not in the program)" ON)
if(STARDRAFT_COLLAB)
    set(STARDRAFT_PLIST_URL_TYPES "<key>CFBundleURLTypes</key>
    <array>
        <dict>
            <key>CFBundleURLName</key>
            <string>io.github.stardraft-editor.invite</string>
            <key>CFBundleURLSchemes</key>
            <array>
                <string>stardraft</string>
            </array>
        </dict>
    </array>")
else()
    set(STARDRAFT_PLIST_URL_TYPES "")
endif()
if(NOT STARDRAFT_VERSION_NAME)
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --abbrev=0 --match "v[0-9]*" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                        OUTPUT_VARIABLE versionTag OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT versionTag)
            execute_process(COMMAND ${GIT_EXECUTABLE} tag --list "v[0-9]*" --sort=-version:refname WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                            OUTPUT_VARIABLE versionTags OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
            string(REGEX MATCH "^[^\n]+" versionTag "${versionTags}")
        endif()
        string(REGEX REPLACE "^v" "" STARDRAFT_VERSION_NAME "${versionTag}")
    endif()
    if(DEFINED ENV{GITHUB_ACTIONS} AND GIT_FOUND)
        if(NOT STARDRAFT_VERSION_NAME)
            execute_process(COMMAND ${GIT_EXECUTABLE} ls-remote --tags --refs origin "v*" WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                            OUTPUT_VARIABLE remoteTags OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET TIMEOUT 60)
            string(REPLACE "\n" ";" remoteTags "${remoteTags}")
            set(releaseVersions "")
            foreach(line IN LISTS remoteTags)
                if(line MATCHES "refs/tags/v([0-9]+(\\.[0-9]+)*)$")  # (releases, no previews)
                    list(APPEND releaseVersions "${CMAKE_MATCH_1}")
                endif()
            endforeach()
            list(LENGTH releaseVersions releaseCount)
            if(releaseCount GREATER 0)
                list(SORT releaseVersions COMPARE NATURAL ORDER DESCENDING)
                list(GET releaseVersions 0 STARDRAFT_VERSION_NAME)
            endif()
        endif()
        set(ciBranch "$ENV{GITHUB_HEAD_REF}")  # (a pull request's branch; else the pushed branch or tag)
        if(NOT ciBranch)
            set(ciBranch "$ENV{GITHUB_REF_NAME}")
        endif()
        string(REGEX REPLACE "[^A-Za-z0-9.]+" "-" ciBranch "${ciBranch}")
        if(NOT STARDRAFT_VERSION_NAME)
            set(STARDRAFT_VERSION_NAME "dev")
        endif()
        set(STARDRAFT_VERSION_NAME "${STARDRAFT_VERSION_NAME}-${ciBranch}-ci")
    endif()
    if(NOT STARDRAFT_VERSION_NAME)
        set(STARDRAFT_VERSION_NAME "dev")
    endif()
endif()
message(STATUS "Version name: ${STARDRAFT_VERSION_NAME}")

# stardraft-cli's version, commit and issues token (`stardraft-cli feedback` files an issue, as the editor's feedback),
# its requests (http_win32.cpp, or http_curl.cpp: the curl program), and its skill: apps/cli/SKILL.md, which
# `stardraft-cli skill` prints, and the MCP server's tools, apps/cli/mcp_tools.json (generated/cli_skill.inc and
# cli_mcp_tools.inc, made again when the file changes).
function(stardraft_cli_file source name array)
    file(READ ${CMAKE_SOURCE_DIR}/apps/cli/${source} hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
    set(made ${CMAKE_BINARY_DIR}/generated/${name})
    file(WRITE ${made}.tmp "// Made by CMakeLists.txt from apps/cli/${source}.\nstatic const unsigned char ${array}[] = {${hex}};\n")
    execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different ${made}.tmp ${made})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/apps/cli/${source})
endfunction()
stardraft_cli_file(SKILL.md cli_skill.inc kCliSkill)
stardraft_cli_file(mcp_tools.json cli_mcp_tools.inc kMcpTools)
# (the version, publicBuild and features10: only for build_stamp.cpp, so that an alpha's or a release's build takes the big files of
# the same commit's build from the compiler cache)
set_source_files_properties(apps/common/build_stamp.cpp PROPERTIES COMPILE_DEFINITIONS
                            "STARDRAFT_VERSION_NAME=\"${STARDRAFT_VERSION_NAME}\";STARDRAFT_PUBLIC_BUILD=${publicBuild};STARDRAFT_FEATURES_1_0=${features10}")
target_compile_definitions(stardraft_cli PRIVATE STARDRAFT_ISSUES_TOKEN="${STARDRAFT_ISSUES_TOKEN}")
target_include_directories(stardraft_cli PRIVATE ${CMAKE_BINARY_DIR}/generated)
add_dependencies(stardraft_cli stardraft_build_info)
if(WIN32)
    target_sources(stardraft_cli PRIVATE apps/common/http_win32.cpp)
    target_link_libraries(stardraft_cli PRIVATE winhttp)
else()
    target_sources(stardraft_cli PRIVATE apps/common/http_curl.cpp)
endif()
# A Windows program's version resource (Explorer: Properties > Details): apps/editor/res/version.rc.in, with the
# numbers of the version name ("0.5 Alpha" is 0.5.0.0, "0.5.0.1" is 0.5.0.1).
function(stardraft_version_rc target fileName description)
    # (the leading numbers only: a daily alpha's date, 0.9.4-alpha.20261207, is not a version part, each at most 65535)
    string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" lead "${STARDRAFT_VERSION_NAME}")
    string(REGEX MATCHALL "[0-9]+" nums "${lead}")
    list(APPEND nums 0 0 0 0)
    list(SUBLIST nums 0 4 nums)
    list(JOIN nums "," STARDRAFT_RC_VERSION)
    set(STARDRAFT_RC_FILE ${fileName})
    set(STARDRAFT_RC_DESCRIPTION ${description})
    configure_file(${CMAKE_SOURCE_DIR}/apps/editor/res/version.rc.in ${CMAKE_BINARY_DIR}/generated/${target}_version.rc @ONLY)
    target_sources(${target} PRIVATE ${CMAKE_BINARY_DIR}/generated/${target}_version.rc)
endfunction()

# The editor's file name: "StarDraft 2" on Windows (StarDraft 2.exe), stardraft on Linux and macOS. A second name
# (-DSTARDRAFT_EXE_NAME=stardraft-testing) lets a build run while StarDraft 2.exe is open. A Windows build folder made
# with the name before (stardraft) gets the new name.
if(WIN32)
    set(STARDRAFT_EXE_NAME "StarDraft 2" CACHE STRING "File name of the editor (without .exe)")
    if(STARDRAFT_EXE_NAME STREQUAL "stardraft")
        set(STARDRAFT_EXE_NAME "StarDraft 2" CACHE STRING "File name of the editor (without .exe)" FORCE)
    endif()
else()
    set(STARDRAFT_EXE_NAME stardraft CACHE STRING "File name of the editor")
endif()

# --- stardraft-next: the new shell's spike (SDL3 + Dear ImGui; research/ports/PLAN.md, phase 4), and kit_demo -------
# Programs of their own beside the editor, on every system. Off: they are not built.
option(STARDRAFT_NEXT "Build stardraft-next (the new shell's spike) and kit-demo" ${STARDRAFT_RENDERER})
if(STARDRAFT_NEXT AND STARDRAFT_RENDERER)
    add_executable(stardraft_next WIN32 MACOSX_BUNDLE apps/next/main.cpp apps/next/kit.cpp)
    target_link_libraries(stardraft_next PRIVATE stardraft_render stardraft_platform imgui)
    set_target_properties(stardraft_next PROPERTIES OUTPUT_NAME stardraft-next  # (Retina: NSHighResolutionCapable)
                          MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/apps/next/Info.plist.in)
    if(APPLE)
        set(fontDir $<TARGET_BUNDLE_CONTENT_DIR:stardraft_next>/Resources/fonts)
    else()
        set(fontDir $<TARGET_FILE_DIR:stardraft_next>/fonts)
    endif()
    if(STARDRAFT_FONT_FILES)
        add_custom_command(TARGET stardraft_next POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${fontDir}
                           COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STARDRAFT_FONT_FILES} ${fontDir})
    endif()
    if(MSVC)
        target_compile_options(stardraft_next PRIVATE /W4 /utf-8)
        target_link_options(stardraft_next PRIVATE /SUBSYSTEM:CONSOLE)  # (it prints what it does; a test run reads it)
    endif()

    # kit_demo: the kit's views on SDL. Its fonts are the same files as stardraft-next's; its icon atlases are copied to
    # res/ beside it.
    add_executable(kit_demo WIN32 MACOSX_BUNDLE apps/kit_sdl/kit_demo.cpp)
    target_link_libraries(kit_demo PRIVATE stardraft_kit_sdl stardraft_render)
    set_target_properties(kit_demo PROPERTIES OUTPUT_NAME kit-demo MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/apps/next/Info.plist.in)
    if(APPLE)
        set(kitDemoDir $<TARGET_BUNDLE_CONTENT_DIR:kit_demo>/Resources)
    else()
        set(kitDemoDir $<TARGET_FILE_DIR:kit_demo>)
    endif()
    add_custom_command(TARGET kit_demo POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${kitDemoDir}/res
                       COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STARDRAFT_ATLASES} ${kitDemoDir}/res)
    if(STARDRAFT_FONT_FILES)
        add_custom_command(TARGET kit_demo POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${kitDemoDir}/fonts
                           COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STARDRAFT_FONT_FILES} ${kitDemoDir}/fonts)
    endif()
    if(MSVC)
        target_compile_options(kit_demo PRIVATE /W4 /utf-8)
        target_link_options(kit_demo PRIVATE /SUBSYSTEM:CONSOLE)
    endif()
endif()

# --- The editor (target stardraft_editor): the portable core (core/core.inc) with the SDL shell (main_sdl.cpp), on
# every system: StarDraft 2.exe on Windows, stardraft on Linux, stardraft.app on macOS. The fonts and atlases go beside
# it (res/, fonts/); on Windows the atlases and Noto Sans are in StarDraft 2.exe (generated/stardraft_editor_files.rc)
# and no fonts go beside it (it uses the system's fonts), so a release is that one file.
if(STARDRAFT_RENDERER)
    set(sdlEditor stardraft_editor)
    set(sdlEditorName "${STARDRAFT_EXE_NAME}")
    add_executable(${sdlEditor} WIN32 MACOSX_BUNDLE apps/editor/main_sdl.cpp apps/editor/core/html_view.cpp apps/editor/vorbis.c apps/editor/res/lang/ko.cpp apps/editor/res/lang/es.cpp
                   apps/editor/res/lang/ru.cpp apps/editor/res/lang/zh.cpp apps/editor/res/lang/fr.cpp apps/editor/res/lang/pt.cpp apps/editor/res/lang/de.cpp apps/common/build_stamp.cpp apps/editor/build_time.cpp ${STARDRAFT_BUILD_TIME})
    target_compile_definitions(${sdlEditor} PRIVATE STARDRAFT_ISSUES_TOKEN="${STARDRAFT_ISSUES_TOKEN}"
                               STARDRAFT_IMMERSIVE=$<BOOL:${STARDRAFT_IMMERSIVE}> STARDRAFT_COLLAB=$<BOOL:${STARDRAFT_COLLAB}>
                               STARDRAFT_TITLE_TAG="${STARDRAFT_TITLE_TAG}")
    target_include_directories(${sdlEditor} PRIVATE apps/common apps/kit apps/kit_sdl apps/editor include src ${stb_SOURCE_DIR} ${CMAKE_BINARY_DIR}/generated)
    add_dependencies(${sdlEditor} stardraft_build_info)  # (build_info.h: the commit that Check for updates compares)
    # Edit > Tools > Simulate (experimental: apps/editor/sdl_simulation.inc)
    target_compile_definitions(${sdlEditor} PRIVATE STARDRAFT_SIMULATION)
    target_link_libraries(${sdlEditor} PRIVATE stardraft_sim stardraft_map_lab)
    if(WIN32)
        # The program's icons (the window, the taskbar, Explorer), its manifest (per monitor DPI, UTF-8, long paths), its
        # version resource, and its files: the icon atlases, the app icon and Noto Sans (the Latin font when Segoe UI is
        # not there; not the Korean and Chinese Noto fonts: each Windows has Malgun Gothic and Microsoft YaHei) as RCDATA
        # named by their path beside the program (shell_sdl_win.inc, embeddedFile).
        set(editorFiles ${CMAKE_BINARY_DIR}/generated/${sdlEditor}_files.rc)
        set(editorFilesText "// Made by CMakeLists.txt: the files that StarDraft 2.exe reads when they are not beside it.\n")
        foreach(f ${STARDRAFT_ATLASES} ${CMAKE_SOURCE_DIR}/apps/editor/res/stardraft.ico)
            get_filename_component(n ${f} NAME)
            string(APPEND editorFilesText "\"res/${n}\" RCDATA \"${f}\"\n")
        endforeach()
        foreach(t ${editorThemes})
            foreach(n skin.txt atlas.png accent1.png accent2.png accent3.png accent4.png accent5.png accent6.png accent7.png)
                string(APPEND editorFilesText "\"res/themes/${t}/${n}\" RCDATA \"${CMAKE_SOURCE_DIR}/tools/themes/skins/${t}-full/${n}\"\n")
                list(APPEND editorThemeFiles ${CMAKE_SOURCE_DIR}/tools/themes/skins/${t}-full/${n})
            endforeach()
        endforeach()
        set(editorFonts ${STARDRAFT_FONT_FILES})
        list(FILTER editorFonts INCLUDE REGEX "/NotoSans-Regular\\.ttf$")
        foreach(f ${editorFonts})
            get_filename_component(n ${f} NAME)
            string(APPEND editorFilesText "\"fonts/${n}\" RCDATA \"${f}\"\n")
        endforeach()
        file(GLOB modPlugins ${CMAKE_SOURCE_DIR}/third_party/samase-plugins/*.dll ${CMAKE_SOURCE_DIR}/third_party/samase-plugins/licence.txt)
        foreach(f ${modPlugins})  # (File > Mod > Plugins: stardraft/mod_plugins.h)
            get_filename_component(n ${f} NAME)
            string(APPEND editorFilesText "\"plugins/${n}\" RCDATA \"${f}\"\n")
        endforeach()
        file(CONFIGURE OUTPUT ${editorFiles} CONTENT "${editorFilesText}")  # (written only when it changes)
        set_source_files_properties(${editorFiles} PROPERTIES OBJECT_DEPENDS "${STARDRAFT_ATLASES};${editorFonts};${editorThemeFiles};${modPlugins}")
        target_sources(${sdlEditor} PRIVATE apps/editor/res/stardraft_sdl.rc apps/editor/stardraft_sdl.manifest ${editorFiles})
        stardraft_version_rc(${sdlEditor} "${sdlEditorName}" "StarDraft 2")
        target_link_libraries(${sdlEditor} PRIVATE dwmapi shell32 ole32 advapi32 comctl32)
    endif()
    target_link_libraries(${sdlEditor} PRIVATE stardraft_kit_sdl stardraft_render stardraft_platform stardraft_kit stardraft_map_preview stardraft litehtml)
    set_target_properties(${sdlEditor} PROPERTIES OUTPUT_NAME "${sdlEditorName}" MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/apps/editor/Info.plist.in)
    if(APPLE)
        # macOS: the menus (mac_menus.mm: the menu bar, the context menus), the trackpad's scrolls, smart zoom and swipes
        # (mac_input.mm: the only event monitors), the window and document look (mac_window.mm), the Dock, Finder and the
        # Settings window (mac_dock.mm), the methods added to SDL's application delegate (mac_app_delegate.mm: the only
        # place that changes it), the icon (res/stardraft.icns, from the .ico by tools/make_icns.py) and the version in
        # Info.plist (numbers only: "0.5 Alpha" is 0.5).
        target_sources(${sdlEditor} PRIVATE apps/editor/mac_menus.mm apps/editor/mac_input.mm apps/editor/mac_window.mm apps/editor/mac_dock.mm
                       apps/editor/mac_app_delegate.mm apps/editor/res/stardraft.icns)
        set_source_files_properties(apps/editor/res/stardraft.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_link_libraries(${sdlEditor} PRIVATE "-framework Cocoa")
        # On ARM clang keeps the machine code of the whole file in memory until its end, for a last step that only code with
        # -Oz uses. Without that step, making main_sdl.cpp's machine code needs 2 GB and not 4.5, and the object is the
        # same.
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
            set_source_files_properties(apps/editor/main_sdl.cpp PROPERTIES COMPILE_OPTIONS -mno-outline)
        endif()
        string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" editorBundleVersion "${STARDRAFT_VERSION_NAME}")
        if(NOT editorBundleVersion)
            set(editorBundleVersion 0.0)
        endif()
        string(REGEX MATCH "^[0-9]+(\\.[0-9]+)?(\\.[0-9]+)?" editorShortVersion "${editorBundleVersion}")
        set_target_properties(${sdlEditor} PROPERTIES MACOSX_BUNDLE_SHORT_VERSION_STRING ${editorShortVersion}
                              MACOSX_BUNDLE_BUNDLE_VERSION ${editorBundleVersion})
        # The maps in Spotlight, the Quick Look extensions' tile colors and --check bundle (mac_dist.mm, with ARC).
        target_sources(${sdlEditor} PRIVATE apps/editor/mac_dist.mm)
        set_source_files_properties(apps/editor/mac_dist.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
        target_link_libraries(${sdlEditor} PRIVATE "-framework CoreSpotlight" "-framework UniformTypeIdentifiers"
                              "-framework Security" "-framework ImageIO" "-framework CoreGraphics")
        # The map type's name in Finder ("StarCraft map", Info.plist) in each language of res/lang/*.tsv:
        # <language>.lproj/InfoPlist.strings in Resources.
        foreach(lang ko es ru zh fr pt de)
            file(STRINGS ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/${lang}.tsv typeLine ENCODING UTF-8 REGEX "^StarCraft map\t")
            string(REGEX REPLACE "^StarCraft map\t([^\r]*).*" "\\1" typeText "${typeLine}")
            set(lproj ${lang})
            if(lang STREQUAL "zh")
                set(lproj zh-Hans)
            elseif(lang STREQUAL "pt")
                set(lproj pt-BR)
            endif()
            set(stringsFile ${CMAKE_BINARY_DIR}/generated/lproj/${lproj}.lproj/InfoPlist.strings)
            file(CONFIGURE OUTPUT ${stringsFile} CONTENT "\"StarCraft map\" = \"${typeText}\";\n")
            target_sources(${sdlEditor} PRIVATE ${stringsFile})
            set_source_files_properties(${stringsFile} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/${lproj}.lproj)
        endforeach()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/ko.tsv
                     ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/es.tsv ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/ru.tsv
                     ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/zh.tsv ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/fr.tsv
                     ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/pt.tsv ${CMAKE_SOURCE_DIR}/apps/editor/res/lang/de.tsv)
        # The Quick Look extensions (apps/quicklook): Finder's icon of a map (thumbnail) and the space bar's preview,
        # each a .appex in the app's Contents/PlugIns. An extension must be in a sandbox (quicklook.entitlements): the
        # build signs it ad hoc with it; tools/ci/mac_dist.sh signs it again for a release (a Developer ID).
        foreach(ql preview thumbnail)
            if(ql STREQUAL "preview")
                set(qlName StarDraftPreview)
                set(qlFrameworks "-framework Cocoa" "-framework Quartz" "-framework QuartzCore")
            else()
                set(qlName StarDraftThumbnail)
                set(qlFrameworks "-framework QuickLookThumbnailing")
            endif()
            set(qlTarget stardraft_ql_${ql})
            add_executable(${qlTarget} MACOSX_BUNDLE apps/quicklook/ql_${ql}.mm)
            set_target_properties(${qlTarget} PROPERTIES OUTPUT_NAME ${qlName} BUNDLE_EXTENSION appex
                                  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/apps/quicklook/Info-${ql}.plist.in
                                  MACOSX_BUNDLE_GUI_IDENTIFIER io.github.stardraft-editor.stardraft.quicklook-${ql}
                                  MACOSX_BUNDLE_SHORT_VERSION_STRING ${editorShortVersion}
                                  MACOSX_BUNDLE_BUNDLE_VERSION ${editorBundleVersion})
            target_compile_options(${qlTarget} PRIVATE -fobjc-arc -fapplication-extension)
            target_link_libraries(${qlTarget} PRIVATE stardraft_map_preview ${qlFrameworks} "-framework Foundation"
                                  "-framework ImageIO" "-framework CoreGraphics")
            target_link_options(${qlTarget} PRIVATE -fapplication-extension "LINKER:-e,_NSExtensionMain")
            add_custom_command(TARGET ${qlTarget} POST_BUILD
                               COMMAND codesign --force --sign - --entitlements ${CMAKE_SOURCE_DIR}/apps/quicklook/quicklook.entitlements
                                       $<TARGET_BUNDLE_DIR:${qlTarget}>
                               VERBATIM)
            add_dependencies(${sdlEditor} ${qlTarget})
            add_custom_command(TARGET ${sdlEditor} POST_BUILD
                               COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_BUNDLE_CONTENT_DIR:${sdlEditor}>/PlugIns
                               COMMAND ditto $<TARGET_BUNDLE_DIR:${qlTarget}> $<TARGET_BUNDLE_CONTENT_DIR:${sdlEditor}>/PlugIns/${qlName}.appex
                               VERBATIM)
        endforeach()
    endif()
    if(APPLE)
        # The command-line program, with the MCP server (docs/dev/agent-interface.md), beside the program in the app.
        add_dependencies(${sdlEditor} stardraft_cli)
        add_custom_command(TARGET ${sdlEditor} POST_BUILD
                           # (a new file, not the old one written over: macOS stops a program whose file changed under its signature, and an agent can have it open)
                           COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${sdlEditor}>/stardraft-cli
                           COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:stardraft_cli> $<TARGET_FILE_DIR:${sdlEditor}>/stardraft-cli
                           VERBATIM)
        set(editorDir $<TARGET_BUNDLE_CONTENT_DIR:${sdlEditor}>/Resources)
    else()
        set(editorDir $<TARGET_FILE_DIR:${sdlEditor}>)
    endif()
    add_custom_command(TARGET ${sdlEditor} POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${editorDir}/res
                       COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STARDRAFT_ATLASES} ${CMAKE_SOURCE_DIR}/apps/editor/res/stardraft.ico ${editorDir}/res)
    if(NOT WIN32)  # (Windows: in StarDraft 2.exe)
        foreach(t ${editorThemes})
            add_custom_command(TARGET ${sdlEditor} POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${editorDir}/res/themes/${t}
                               COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/tools/themes/skins/${t}-full ${editorDir}/res/themes/${t})
        endforeach()
    endif()
    if(STARDRAFT_FONT_FILES AND NOT WIN32)  # (Windows: the system's fonts, and Noto Sans in StarDraft 2.exe)
        add_custom_command(TARGET ${sdlEditor} POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${editorDir}/fonts
                           COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STARDRAFT_FONT_FILES} ${editorDir}/fonts)
    endif()
    if(MSVC)
        # (main_sdl.cpp holds the whole editor: more sections than the default allows)
        target_compile_options(${sdlEditor} PRIVATE /W4 /utf-8 /bigobj)
        set_source_files_properties(apps/editor/vorbis.c PROPERTIES COMPILE_OPTIONS /W0)  # (stb_vorbis: not our code)
        # Symbols for Release, to read crash dumps (StarDraft 2.pdb: a release keeps them in a draft release). /Z7: the
        # debug information goes into each .obj (a compiler cache, sccache, can keep it) and the linker writes the pdb.
        target_compile_options(${sdlEditor} PRIVATE $<$<CONFIG:Release>:/Z7>)
        target_link_options(${sdlEditor} PRIVATE $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF>)
    endif()
endif()

# --- Linux and the BSDs: the desktop's files and the install (packaging/linux, docs/dev/linux-packaging.md) ----------
# `cmake --install <build> --component stardraft` puts the editor and stardraft-cli in <prefix>/bin, their fonts and icon atlases in <prefix>/share/stardraft (the
# program looks there when they are not beside it), the .desktop file, the icons (hicolor), the file types
# (shared-mime-info), the metainfo and the map thumbnailer (stardraft-thumbnailer) in <prefix>/share. The AppImage
# (tools/ci/linux_appimage.sh) and the Flatpak (packaging/flatpak) are made from it.
if(UNIX AND NOT APPLE AND STARDRAFT_RENDERER)
    # A program that runs on older systems too (the AppImage): the C++ library in the program, not the system's.
    option(STARDRAFT_STATIC_LIBSTDCXX "Link libstdc++ and libgcc statically (the AppImage)" OFF)
    if(STARDRAFT_STATIC_LIBSTDCXX)
        target_link_options(stardraft_editor PRIVATE -static-libstdc++ -static-libgcc)
        target_link_options(stardraft_cli PRIVATE -static-libstdc++ -static-libgcc)
    endif()
    add_dependencies(stardraft_editor stardraft_cli)  # (the MCP server, beside the program: docs/dev/agent-interface.md)
    # The file dialogs are the desktop portal's (SDL: org.freedesktop.portal.FileChooser, over D-Bus), else zenity's: SDL
    # has the portal only when it was built with D-Bus (libdbus-1-dev). STARDRAFT_REQUIRE_DBUS (CI, the packages)
    # stops the build without it.
    option(STARDRAFT_REQUIRE_DBUS "Stop when SDL is built without D-Bus (no portal file dialogs)" OFF)
    # (SDL's configure writes its build config here first; HAVE_DBUS_DBUS_H turns SDL's D-Bus parts on)
    set(sdlDbus OFF)
    set(sdlBuildConfig ${sdl3_BINARY_DIR}/CMakeFiles/SDL_build_config.h.intermediate)
    if(EXISTS ${sdlBuildConfig})
        file(STRINGS ${sdlBuildConfig} dbusLine REGEX "^#define HAVE_DBUS_DBUS_H 1")
        if(dbusLine)
            set(sdlDbus ON)
        endif()
    endif()
    if(sdlDbus)
        message(STATUS "SDL has D-Bus: the file dialogs are the desktop portal's (zenity when there is no portal)")
    elseif(STARDRAFT_REQUIRE_DBUS)
        message(FATAL_ERROR "SDL is built without D-Bus: install libdbus-1-dev (the desktop portal's file dialogs)")
    else()
        message(WARNING "SDL is built without D-Bus (no libdbus-1-dev): the file dialogs are zenity's only")
    endif()

    # The thumbnailer: a map's picture for the file managers (apps/quicklook/thumbnailer_xdg.cpp).
    add_executable(stardraft_thumbnailer apps/quicklook/thumbnailer_xdg.cpp)
    target_link_libraries(stardraft_thumbnailer PRIVATE stardraft_map_preview)
    set_target_properties(stardraft_thumbnailer PROPERTIES OUTPUT_NAME stardraft-thumbnailer)
    if(STARDRAFT_STATIC_LIBSTDCXX)
        target_link_options(stardraft_thumbnailer PRIVATE -static-libstdc++ -static-libgcc)
    endif()
    add_dependencies(stardraft_editor stardraft_thumbnailer)

    include(cmake/linux_desktop.cmake)
    set(linuxDesktopDir ${CMAKE_BINARY_DIR}/generated/linux)
    stardraft_linux_desktop_files(${linuxDesktopDir} "${STARDRAFT_VERSION_NAME}")
    set(linuxId io.github.stardraft_editor.StarDraft)
    include(GNUInstallDirs)
    install(TARGETS stardraft_editor stardraft_cli stardraft_thumbnailer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT stardraft)
    install(FILES ${STARDRAFT_ATLASES} ${CMAKE_SOURCE_DIR}/apps/editor/res/stardraft.ico DESTINATION ${CMAKE_INSTALL_DATADIR}/stardraft/res COMPONENT stardraft)
    foreach(t ${editorThemes})
        install(DIRECTORY ${CMAKE_SOURCE_DIR}/tools/themes/skins/${t}-full/ DESTINATION ${CMAKE_INSTALL_DATADIR}/stardraft/res/themes/${t} COMPONENT stardraft)
    endforeach()
    if(STARDRAFT_FONT_FILES)
        install(FILES ${STARDRAFT_FONT_FILES} DESTINATION ${CMAKE_INSTALL_DATADIR}/stardraft/fonts COMPONENT stardraft)
    endif()
    install(FILES ${linuxDesktopDir}/${linuxId}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT stardraft)
    install(FILES ${linuxDesktopDir}/${linuxId}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo COMPONENT stardraft)
    install(FILES ${linuxDesktopDir}/${linuxId}.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages COMPONENT stardraft)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/linux/${linuxId}.thumbnailer DESTINATION ${CMAKE_INSTALL_DATADIR}/thumbnailers COMPONENT stardraft)
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/packaging/linux/icons/hicolor DESTINATION ${CMAKE_INSTALL_DATADIR}/icons COMPONENT stardraft)
endif()

# --- StarDraft-latest.exe (Windows): starts a copy of the newest build of the editor (stardraft-testing.exe, else
# StarDraft 2.exe; pin it to Start), so builds can go on while it runs. Only the checkout's own build folder (build/)
# makes it: another build folder (a release candidate's) would point it at its own editor.
if(WIN32 AND STARDRAFT_RENDERER AND CMAKE_BINARY_DIR STREQUAL "${CMAKE_SOURCE_DIR}/build")
    add_executable(stardraft_latest WIN32 apps/latest/main.cpp apps/latest/latest.rc)
    target_link_libraries(stardraft_latest PRIVATE shell32 ole32 advapi32)
    target_compile_definitions(stardraft_latest PRIVATE UNICODE _UNICODE)
    # It goes into the repository's root (not under build/), and finds the editor in the build folder.
    set_target_properties(stardraft_latest PROPERTIES OUTPUT_NAME StarDraft-latest RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_SOURCE_DIR}
                                                       RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_SOURCE_DIR} RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR})
    target_compile_definitions(stardraft_latest PRIVATE STARDRAFT_BUILD_DIR=L"$<TARGET_FILE_DIR:stardraft_editor>" STARDRAFT_EDITOR_NAME=L"${STARDRAFT_EXE_NAME}")
    add_dependencies(stardraft_editor stardraft_latest)  # built with the editor
    # stardraft_quick: the editor for a quick look at a change, made by StarDraft-dev-launcher.exe. The same sources, libraries and settings as
    # stardraft_editor, but main_sdl.cpp is not optimized and has a precompiled header: a build takes less than half of the time.
    # And it is cut into parts that compile at the same time (tools/split_editor.py; with no Python it is one file): one for
    # each processor, at most 8, and one for each 2 GB of memory. After a change in a function's body only its part compiles again.
    set(quickSources $<TARGET_PROPERTY:stardraft_editor,SOURCES>)
    if(Python3_Interpreter_FOUND)
        cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
        cmake_host_system_information(RESULT memory QUERY TOTAL_PHYSICAL_MEMORY)  # (MB)
        math(EXPR quickParts "${memory} / 2000")
        foreach(most ${cores} 8)
            if(quickParts GREATER most)
                set(quickParts ${most})
            endif()
        endforeach()
        if(quickParts LESS 2)
            set(quickParts 2)
        endif()
        set(quickFolder ${CMAKE_BINARY_DIR}/generated/quick)
        set(quickFiles "")
        math(EXPR last "${quickParts} - 1")
        foreach(k RANGE ${last})
            list(APPEND quickFiles ${quickFolder}/part${k}.cpp)
        endforeach()
        # (the stamp is new after each run; a part only when its text changed)
        add_custom_command(OUTPUT ${quickFolder}/parts.stamp BYPRODUCTS ${quickFiles}
                           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/split_editor.py --out ${quickFolder} --parts ${quickParts}
                           COMMAND ${CMAKE_COMMAND} -E touch ${quickFolder}/parts.stamp
                           DEPENDS ${CMAKE_SOURCE_DIR}/tools/split_editor.py ${editorSources}
                           COMMENT "Cutting main_sdl.cpp into ${quickParts} parts" VERBATIM)
        set_source_files_properties(${quickFiles} PROPERTIES GENERATED TRUE)
        set(quickSources $<FILTER:$<TARGET_PROPERTY:stardraft_editor,SOURCES>,EXCLUDE,main_sdl\\.cpp$> ${quickFiles} ${quickFolder}/parts.stamp)
    endif()
    add_executable(stardraft_quick WIN32 EXCLUDE_FROM_ALL ${quickSources})
    foreach(p COMPILE_DEFINITIONS INCLUDE_DIRECTORIES LINK_LIBRARIES)
        get_target_property(v stardraft_editor ${p})
        set_property(TARGET stardraft_quick PROPERTY ${p} "${v}")
    endforeach()
    target_compile_options(stardraft_quick PRIVATE /utf-8 /bigobj $<$<CONFIG:Release>:/Od /Ob0 /GS- /w>)
    target_precompile_headers(stardraft_quick PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/apps/editor/dev_pch.h>)
    target_link_options(stardraft_quick PRIVATE $<$<CONFIG:Release>:/INCREMENTAL>)
    set_target_properties(stardraft_quick PROPERTIES OUTPUT_NAME stardraft-quick)
    add_dependencies(stardraft_quick stardraft_build_info)
    # StarDraft-dev-launcher.exe: the same, but first it takes the newest commits of master and builds the editor when its sources changed
    # (apps/latest/update.h). Built by name (stardraft_dev), not with the editor: a build that it runs cannot replace it.
    add_executable(stardraft_dev WIN32 EXCLUDE_FROM_ALL apps/latest/main.cpp apps/latest/update.h apps/latest/dev.rc)
    target_link_libraries(stardraft_dev PRIVATE shell32 ole32 advapi32 comctl32)
    set_target_properties(stardraft_dev PROPERTIES OUTPUT_NAME StarDraft-dev-launcher RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_SOURCE_DIR}
                                                    RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_SOURCE_DIR} RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR})
    target_compile_definitions(stardraft_dev PRIVATE UNICODE _UNICODE STARDRAFT_BUILD_DIR=L"$<TARGET_FILE_DIR:stardraft_editor>" STARDRAFT_EDITOR_NAME=L"${STARDRAFT_EXE_NAME}"
                                                     STARDRAFT_DEV_CMAKE=L"${CMAKE_COMMAND}" STARDRAFT_DEV_BINARY=L"${CMAKE_BINARY_DIR}" STARDRAFT_DEV_SOURCE=L"${CMAKE_SOURCE_DIR}")
endif()
