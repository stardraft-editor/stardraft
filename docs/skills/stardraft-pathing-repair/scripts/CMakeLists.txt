cmake_minimum_required(VERSION 3.20)
project(stardraft_pathing_repair LANGUAGES C CXX)

include(FetchContent)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
option(STORM_UNICODE "Use wide Windows paths in StormLib" WIN32)
option(CASC_UNICODE "Use wide Windows paths in CascLib" WIN32)
set(STORM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(STORM_USE_BUNDLED_LIBRARIES ON CACHE BOOL "" FORCE)
set(CASC_BUILD_STATIC_LIB ON CACHE BOOL "" FORCE)
set(CASC_BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
if(WIN32)
    set(STORM_UNICODE ON CACHE BOOL "" FORCE)
    set(CASC_UNICODE ON CACHE BOOL "" FORCE)
endif()

set(STARDRAFT_SOURCE "" CACHE PATH "StarDraft source checkout")
if(NOT STARDRAFT_SOURCE)
    get_filename_component(STARDRAFT_SOURCE "../../../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
if(NOT EXISTS "${STARDRAFT_SOURCE}/src/pathing_regions.cpp")
    message(FATAL_ERROR "Set STARDRAFT_SOURCE to the StarDraft source checkout")
endif()

FetchContent_Declare(StormLib
    GIT_REPOSITORY https://github.com/ladislav-zezula/StormLib.git
    GIT_TAG v9.30
    GIT_SHALLOW TRUE)
FetchContent_Declare(CascLib
    GIT_REPOSITORY https://github.com/ladislav-zezula/CascLib.git
    GIT_TAG 38a34665624b8775bb875274b36191b21c38d97b)
FetchContent_MakeAvailable(StormLib CascLib)
if(NOT WIN32)
    target_compile_definitions(casc_static PRIVATE LPDWORD=PDWORD)
endif()
find_package(Threads REQUIRED)

add_executable(stardraft-pathing-repair
    repair.cpp
    "${STARDRAFT_SOURCE}/src/chk.cpp"
    "${STARDRAFT_SOURCE}/src/game_data.cpp"
    "${STARDRAFT_SOURCE}/src/map_file.cpp"
    "${STARDRAFT_SOURCE}/src/pathing_regions.cpp"
    "${STARDRAFT_SOURCE}/src/tileset.cpp")
target_include_directories(stardraft-pathing-repair PRIVATE "${STARDRAFT_SOURCE}/include")
target_compile_features(stardraft-pathing-repair PRIVATE cxx_std_20)
target_link_libraries(stardraft-pathing-repair PRIVATE storm casc_static Threads::Threads)
if(WIN32)
    target_compile_definitions(stardraft-pathing-repair PRIVATE UNICODE _UNICODE NOMINMAX)
endif()
