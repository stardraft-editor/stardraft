#pragma once

#include <filesystem>

namespace stardraft {
class GameData;
struct Json;
}

stardraft::Json runPathingRepair(stardraft::GameData& game, const std::filesystem::path& source,
                                 const std::filesystem::path& output, const stardraft::Json& options);
