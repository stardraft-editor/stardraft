// The game's files: `game_file <install dir> list [text in the name]`, `game_file <install dir> get <name> <file>`.
#include <cstdio>
#include <fstream>

#include "stardraft/game_data.h"

int main(int argc, char** argv) {
    if (argc < 3) return std::puts("usage: game_file <install dir> list [text] | get <name> <file>"), 2;
    stardraft::GameData data;
    std::string err;
    if (!data.open(argv[1], err)) return std::printf("%s\n", err.c_str()), 1;
    if (std::string(argv[2]) == "list") {
        for (const std::string& n : data.listFiles())
            if (argc < 4 || n.find(argv[3]) != std::string::npos) std::printf("%s\n", n.c_str());
        return 0;
    }
    stardraft::Bytes b;
    if (argc < 5 || !data.readFile(argv[3], b, err)) return std::printf("%s\n", err.c_str()), 1;
    std::ofstream(argv[4], std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    return 0;
}
