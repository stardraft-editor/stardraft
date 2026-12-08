#pragma once

// StarDraft's stand-in for the parts of libchk that the LangUMS compiler uses (namespace CHK, the same names).
// libchk has no license, so none of its code is here: this file is StarDraft's own (MIT), written from public facts:
//  - the TRIG layout and the condition, action, comparison, modifier, resource and score values: the staredit.net
//    wiki's Scenario.chk page and StarDraft's include/stardraft/classic_triggers.h;
//  - the UPRP (CUWP slot) and UPUS layouts: the staredit.net wiki's Scenario.chk page;
//  - the unit, player and AI script names: the language's names, from the "Built-in constants" part of LangUMS's
//    README (MIT); a unit's index is its unit type id (the README lists them in id order);
//  - the AI scripts' four letters: the game's scripts (scripts\aiscript.bin).
// The chunks that need the map (strings, locations) are interfaces: StarDraft fills them from its map model
// (src/dynamic_triggers.cpp). The others hold their bytes.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace CHK
{

    enum class ChunkType : uint8_t { STR, MRGN, UPRP, UPUS, TRIG };

    enum class TriggerConditionType : uint8_t
    {
        NoCondition = 0, CountdownTimer = 1, Command = 2, Bring = 3, Accumulate = 4, Kill = 5, CommandTheMost = 6,
        CommandsTheMostAt = 7, MostKills = 8, HighestScore = 9, MostResources = 10, Switch = 11, ElapsedTime = 12,
        MissionBriefing = 13, Opponents = 14, Deaths = 15, CommandTheLeast = 16, CommandTheLeastAt = 17, LeastKills = 18,
        LowestScore = 19, LeastResources = 20, Score = 21, Always = 22, Never = 23,
    };

    enum class TriggerActionType : uint8_t
    {
        NoAction = 0, Victory = 1, Defeat = 2, PreserveTrigger = 3, Wait = 4, PauseGame = 5, UnpauseGame = 6,
        Transmission = 7, PlayWAV = 8, DisplayTextMessage = 9, CenterView = 10, CreateUnitWithProperties = 11,
        SetMissionObjectives = 12, SetSwitch = 13, SetCountdownTimer = 14, RunAIScript = 15, RunAIScriptAtLocation = 16,
        LeaderBoardControl = 17, LeaderBoardControlAtLocation = 18, LeaderBoardResources = 19, LeaderBoardKills = 20,
        LeaderBoardPoints = 21, KillUnit = 22, KillUnitAtLocation = 23, RemoveUnit = 24, RemoveUnitAtLocation = 25,
        SetResources = 26, SetScore = 27, MinimapPing = 28, TalkingPortrait = 29, MuteUnitSpeech = 30,
        UnmuteUnitSpeech = 31, LeaderboardComputerPlayers = 32, LeaderboardGoalControl = 33,
        LeaderboardGoalControlAtLocation = 34, LeaderboardGoalResources = 35, LeaderboardGoalKills = 36,
        LeaderboardGoalPoints = 37, MoveLocation = 38, MoveUnit = 39, LeaderboardGreed = 40, SetNextScenario = 41,
        SetDoodadState = 42, SetInvincibility = 43, CreateUnit = 44, SetDeaths = 45, Order = 46, Comment = 47,
        GiveUnitsToPlayer = 48, ModifyUnitHitPoints = 49, ModifyUnitEnergy = 50, ModifyUnitShieldPoints = 51,
        ModifyUnitResourceAmount = 52, ModifyUnitHangerCount = 53, PauseTimer = 54, UnpauseTimer = 55, Draw = 56,
        SetAllianceStatus = 57, DisableDebugMode = 58, EnableDebugMode = 59,
    };

    enum class TriggerComparisonType : uint8_t { AtLeast = 0, AtMost = 1, SwitchSet = 2, SwitchCleared = 3, Exactly = 10 };

    // The action's modifier byte: switch actions, states, orders and the number modifiers.
    enum class TriggerActionState : uint8_t
    {
        Move = 0, Patrol = 1, Attack = 2,
        SetSwitch = 4, ClearSwitch = 5, ToggleSwitch = 6, SetTo = 7, Add = 8, Subtract = 9, RandomizeSwitch = 11,
    };

    enum class ScoreType : uint8_t
    {
        Total = 0, Units = 1, Buildings = 2, UnitsAndBuildings = 3, Kills = 4, Razings = 5, KillsAndRazings = 6, Custom = 7,
    };

    enum class ResourceType : uint8_t { Ore = 0, Gas = 1, OreAndGas = 2 };

    enum class PlayerId : uint8_t
    {
        Player1 = 0, Player2, Player3, Player4, Player5, Player6, Player7, Player8, Player9, Player10, Player11, Player12,
        None = 12, CurrentPlayer = 13, Foes = 14, Allies = 15, NeutralPlayers = 16, AllPlayers = 17,
        Force1 = 18, Force2 = 19, Force3 = 20, Force4 = 21, NonAlliedVictoryPlayers = 26,
    };

    // The trigger layout (2400 bytes): 16 conditions of 20 bytes, 64 actions of 32 bytes, the flags, 28 bytes of players
    // (27 groups and the index of the action that runs now).
    struct TriggerCondition
    {
        uint32_t m_Location = 0;
        uint32_t m_Group = 0;
        uint32_t m_Quantity = 0;
        uint16_t m_UnitId = 0;
        TriggerComparisonType m_Comparison = TriggerComparisonType::AtLeast;
        TriggerConditionType m_Condition = TriggerConditionType::NoCondition;
        uint8_t m_Arg0 = 0;   // resource type, score type or switch
        uint8_t m_Flags = 0;
        uint16_t m_Arg1 = 0;  // (internal)
    };
    static_assert(sizeof(TriggerCondition) == 20, "a condition is 20 bytes");

    struct TriggerAction
    {
        uint32_t m_Source = 0;          // location (1-based)
        uint32_t m_TriggerText = 0;     // string id
        uint32_t m_WAVStringIndex = 0;  // string id
        uint32_t m_Milliseconds = 0;
        uint32_t m_Group = 0;           // first player or group
        uint32_t m_Arg0 = 0;            // second value: number, player, location, switch, AI script, CUWP slot
        uint16_t m_Arg1 = 0;            // unit type, resource type, score type, alliance status
        TriggerActionType m_ActionType = TriggerActionType::NoAction;
        uint8_t m_Modifier = 0;
        uint8_t m_Flags = 0;
        uint8_t m_Padding = 0;
        uint16_t m_Internal = 0;
    };
    static_assert(sizeof(TriggerAction) == 32, "an action is 32 bytes");

    struct Trigger
    {
        TriggerCondition m_Conditions[16] = {};
        TriggerAction m_Actions[64] = {};
        uint32_t m_ExecutionFlags = 0;
        uint8_t m_ExecutionMask[28] = {};
    };
    static_assert(sizeof(Trigger) == 2400, "a trigger is 2400 bytes");

    // UPRP: 64 unit property slots (CUWP) of 20 bytes.
    enum class CUWPSpecialPropertiesFlag : uint16_t
    {
        CloakIsValid = 1, BurrowIsValid = 2, InTransitIsValid = 4, HallucinatedIsValid = 8, InvincibleIsValid = 16,
    };
    enum class CUWPDataElementFlag : uint16_t
    {
        OwnerIsValid = 1, HitPointsIsValid = 2, ShieldPointsIsValid = 4, EnergyIsValid = 8, ResourceAmountIsValid = 16,
        HangarCountIsValid = 32,
    };
    enum class CUWPFlag : uint16_t { Cloaked = 1, Burrowed = 2, InTransit = 4, Hallucinated = 8, Invincible = 16 };

    struct CUWPSlot
    {
        uint16_t m_ValidSpecialProperties = 0;
        uint16_t m_ValidDataElements = 0;
        uint8_t m_OwnerId = 0;
        uint8_t m_HitPoints = 0;     // percent
        uint8_t m_ShieldPoints = 0;  // percent
        uint8_t m_Energy = 0;        // percent
        uint32_t m_ResourceAmount = 0;
        uint16_t m_HangarCount = 0;
        uint16_t m_Flags = 0;
        uint32_t m_Unused = 0;
    };
    static_assert(sizeof(CUWPSlot) == 20, "a CUWP slot is 20 bytes");

    class IChunk
    {
        public:
        virtual ~IChunk() = default;
    };

    // The map's strings. Ids here are 0-based (the map's string id - 1); -1: none.
    class STRChunk : public IChunk
    {
        public:
        virtual int InsertString(const std::string& text) = 0;
        virtual int FindString(const std::string& text) = 0;
    };

    // The map's locations: the 0-based location whose name is the 1-based string id; -1: none.
    class MRGNChunk : public IChunk
    {
        public:
        virtual int FindLocation(unsigned int stringId) = 0;
    };

    class UPRPChunk : public IChunk
    {
        public:
        CUWPSlot* GetSlot(int index) { return &m_Slots[size_t(index)]; }
        std::array<CUWPSlot, 64> m_Slots{};
    };

    class UPUSChunk : public IChunk
    {
        public:
        int FindFreeSlot() const
        {
            for (int i = 0; i < 64; i++)
            {
                if (!m_Used[size_t(i)]) return i;
            }
            return -1;
        }
        void SetUsed(int index, bool used) { m_Used[size_t(index)] = used ? 1 : 0; }
        std::array<uint8_t, 64> m_Used{};
    };

    class TRIGChunk : public IChunk
    {
        public:
        const std::vector<char>& GetBytes() const { return m_Bytes; }
        void SetBytes(const std::vector<char>& bytes) { m_Bytes = bytes; }
        size_t GetTriggersCount() const { return m_Bytes.size() / sizeof(Trigger); }
        std::vector<char> m_Bytes;
    };

    // The chunks of one compile (not owned).
    class File
    {
        public:
        void SetChunk(ChunkType type, IChunk* chunk) { m_Chunks[type] = chunk; }

        template <typename T>
        T* GetFirstChunk(ChunkType type)
        {
            auto it = m_Chunks.find(type);
            return it == m_Chunks.end() ? nullptr : static_cast<T*>(it->second);
        }

        private:
        std::map<ChunkType, IChunk*> m_Chunks;
    };

    // A unit type id.
    enum class UnitType : uint8_t {};

}

// The name tables (names.h):
//  - UnitsByName[233]: the language's unit names (LangUMS README, "Unit"); index = unit type id. 228 None, 229-232 the
//    groups.
//  - PlayersByName[27]: the language's player names (LangUMS README, "Player"); index = the game's player or group id.
//    The game's groups that the language does not name are empty (no name matches them).
//  - UnusedUnitTypes: the unit types whose death counters LangUMS takes for its registers by default (the units of
//    LangUMS's registermap.txt): types that a map does not place or make in a normal game.
//  - AIScriptTypeNames, AIScriptNames: the language's AI script names (LangUMS README, "AIScript") and the game's four
//    letters of each.
#include "names.h"
