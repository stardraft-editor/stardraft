#pragma once
// A map as the game wants it for a mission (docs/spec/game-mods.md SCR-288, SCR-289, SCR-297, SCR-298). The three StarCraft campaigns run the game without Brood
// War: a map of VER 205 or 206 does not start there, and one of VER 63 needs the original sections (IVER, UNIS, UPGS, TECS, UPGR, PTEC) beside
// the ones for Brood War. The game's own maps there have VER 59 and the original sections only.

#include <string>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;

enum class MissionMapFit {
    Fits,
    LeavesOut,  // it starts, but the game leaves out what `what` names
    Converts,   // missionMapConvert makes it fit (`what`: what the game leaves out then)
    BroodWar,   // a tileset of Brood War (`what`): it does not start
    Eud         // data of an EUD map in its texts, which a conversion would lose
};
// Of a map for a StarCraft campaign. `what`: a few names ("Zerg Lurker, Zerg Devourer").
MissionMapFit missionMapFit(const GameData& game, const Chk& chk, std::string* what = nullptr);
// VER 63, the original sections with the values that the map has, and the strings in STR. False: `error`, and nothing changed.
bool missionMapConvert(Chk& chk, std::string& error);
// The map has one human and no computer: a Victory counts as a draw then, and the campaign does not go on.
bool missionMapAlone(const Chk& chk);
// A new mission's players: player 1, a human of `race` (0 Zerg, 1 Terran, 2 Protoss), with a start location in the middle, and player 2, a computer
// with a force of its own, a start location and a Supply Depot in the corner: without an opponent no victory counts.
bool missionMapStart(Chk& chk, const GameData& game, int race, std::string& error);

}  // namespace stardraft
