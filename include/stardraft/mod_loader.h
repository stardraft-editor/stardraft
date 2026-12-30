#pragma once

// Samase, the loader that starts StarCraft: Remastered with a mod's folder and packs a mod into one program
// (docs/dev/research-game-mods.md). StarDraft does not include it: the user gets it with one click, into
//   %LOCALAPPDATA%\StarDraft\samase\samase64.exe
// or selects a file of their own.
// Windows only, as the loader is.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace stardraft::mod_loader {

inline constexpr const char* kSource = "github.com/BoneHorror/sezam";  // where the loader's author has the newest builds shared

// The user's own file in place of StarDraft's copy (empty: the copy again).
void use(const std::filesystem::path& file);
bool isProgram(const std::filesystem::path& file);  // it starts as a Windows program does
// The user's own file, else StarDraft's copy (the variable STARDRAFT_SAMASE names another one: tests). Empty: there is none, or
// the user's own file is gone.
std::filesystem::path find();
// Downloads the newest build in place of the copy that is there. Needs curl (it comes with Windows).
bool install(std::string& error, const std::function<void(const std::string&)>& progress = {});

// The command lines: the game with a mod's folder, and the folder as one program.
std::vector<std::string> startArgs(const std::filesystem::path& loader, const std::filesystem::path& folder, const std::filesystem::path& map = {});  // (map: the game starts it at once)
std::vector<std::string> packArgs(const std::filesystem::path& loader, const std::filesystem::path& folder, const std::filesystem::path& program,
                                  const std::string& name);

// The size and the address of the file in GitHub's answer about it. False: not such an answer, or another address.
bool parseListing(const std::string& json, uint64_t& size, std::string& url, std::string& version);

}  // namespace stardraft::mod_loader
