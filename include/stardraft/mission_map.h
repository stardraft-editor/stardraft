#pragma once
// A map as the game wants it for a mission (docs/spec/game-mods.md SCR-288, SCR-289, SCR-297, SCR-298). The three StarCraft campaigns run the game without Brood
// War: a map of VER 205 or 206 does not start there, and one of VER 63 needs the original sections (IVER, UNIS, UPGS, TECS, UPGR, PTEC) beside
// the ones for Brood War. The game's own maps there have VER 59 and the original sections only.

#include <string>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;

enum class MissionMapFit { Fits, Converts, BroodWar };  // Converts: missionMapConvert makes it fit; BroodWar: it has content that StarCraft alone has not
// Of a map for a StarCraft campaign. `what`: the Brood War content, a few names ("Twilight, Zerg Lurker").
MissionMapFit missionMapFit(const GameData& game, const Chk& chk, std::string* what = nullptr);
// VER 63, the original sections with the values that the map has, and the strings in STR. False: `error`, and nothing changed.
bool missionMapConvert(Chk& chk, std::string& error);
// A new mission's players: player 1 is the only human, of `race` (0 Zerg, 1 Terran, 2 Protoss), with a start location in the middle.
bool missionMapStart(Chk& chk, const GameData& game, int race, std::string& error);

}  // namespace stardraft
