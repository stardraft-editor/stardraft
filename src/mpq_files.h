#pragma once

// The game's files from StarCraft 1.16.1's MPQs, with an optional folder of loose files over them (a mod's).

#include <StormLib.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "stardraft/game_data.h"

namespace stardraft::mpq {

// StormLib's path of a file: the path's own character type (wchar_t on Windows with UNICODE, char elsewhere).
std::basic_string<TCHAR> nativePath(const std::filesystem::path& p);
// `name` in the folder `dir`: as written, else (Linux and macOS, whose file names have case) the entry whose name is
// the same in any case, as Windows finds it. Empty `dir`: empty.
std::filesystem::path childAnyCase(const std::filesystem::path& dir, const std::string& name);
// The loose file of a 1.16.1 name (arr\\units.datex) under `loose`, each part of the name in any case.
std::filesystem::path looseFile(const std::filesystem::path& loose, const std::string& n);
// The files of `loose` (empty: none), then those of `mpqs`, the first one first. Null when no archive opens.
std::unique_ptr<FileSource> layeredFiles(std::filesystem::path loose, const std::vector<std::filesystem::path>& mpqs);
// The MPQs of the StarCraft 1.16.1 folder `dir` that are there: the game's files (patch_rt, BrooDat, StarDat), then its
// CD archives last (the music, the briefing music among it, is only in those).
std::vector<std::filesystem::path> gameArchives(const std::filesystem::path& dir);

}  // namespace stardraft::mpq
