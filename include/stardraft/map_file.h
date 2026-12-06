#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

// Path of the scenario inside a .scm/.scx MPQ archive.
inline constexpr const char* kChkArchivePath = "staredit\\scenario.chk";

struct ArchiveFile {
    std::string name;
    Bytes data;
};

// Read one file (by default staredit\scenario.chk) from a .scm/.scx archive.
bool readMapFile(const std::filesystem::path& mapPath, Bytes& out, std::string& error,
                 const char* nameInArchive = kChkArchivePath);

// The scenario (staredit\scenario.chk) of a .scm/.scx. When the archive's default copy is missing, does not read or is
// empty, the copy of another locale (language) in the archive, as Chkdraft reads it (a protection trick: the default
// copy is a decoy). `otherLocale`: set when the scenario came from such a copy (map_protection.h).
bool readMapChk(const std::filesystem::path& mapPath, Bytes& chkOut, std::string& error, bool* otherLocale = nullptr);

// Can a file of this name go into a map and come back? Not the scenario, the archive's internal files, or a name that
// looks like StormLib's name for a file with no name.
bool archiveNameUsable(const std::string& name);

// Read every file in the archive except the internal (listfile)/(attributes)/(signature).
// Files are found through the archive's listfile plus `extraNames` (e.g. WAV paths taken
// from the string table, for maps whose listfile was removed). Names that are not
// present are skipped. Files other than scenario.chk that fail to read (e.g. Blizzard's
// blizzard_2.cnd, junk entries in protected maps) are left out and listed in `unreadable`,
// as are files whose names are unknown (StormLib pseudo-names like "File00000001.wav").
bool readMapFiles(const std::filesystem::path& mapPath, std::vector<ArchiveFile>& out, std::string& error,
                  const std::vector<std::string>& extraNames = {},
                  std::vector<std::string>* unreadable = nullptr);

// Write a map archive at `dstPath` holding `chk` plus `otherFiles`. The archive is
// always rebuilt from scratch (MPQ v1, PKWARE implode) into a temporary file that
// then replaces `dstPath`, so `dstPath` may be the map the files were read from. `finish`, when given, runs on the
// temporary file before it replaces `dstPath` (an SC:R Enhanced script package goes after the archive there); when it
// returns false (with `error`), the temporary file goes and `dstPath` stays as it was.
using MapWriteFinish = std::function<bool(const std::filesystem::path& written, std::string& error)>;
bool writeMap(const std::filesystem::path& dstPath, const Bytes& chk,
              const std::vector<ArchiveFile>& otherFiles, std::string& error, const MapWriteFinish& finish = {});

}  // namespace stardraft
