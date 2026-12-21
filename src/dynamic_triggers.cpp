// Dynamic triggers: LangUMS (third_party/langums, MIT) against StarDraft's map model. See dynamic_triggers.h.
#include "stardraft/dynamic_triggers.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>

#include "stardraft/classic_triggers.h"
#include "stardraft/eud_project.h"
#include "stardraft/locations.h"
#include "stardraft/strings.h"
#include "stardraft/units.h"

#include "src/compiler/compiler.h"
#include "src/compiler/ir.h"
#include "src/parser/ast_optimizer.h"
#include "src/parser/parser.h"
#include "src/parser/preprocessor.h"
#include "src/parser/template_instantiator.h"

namespace stardraft {

namespace {

using namespace LangUMS;

constexpr int kPlayersWithCounters = 8;
constexpr int kTriggerOwner = 8;  // LangUMS's default owner of its triggers: Player 8 (1-based)
constexpr int kOwnrComputer = 5;  // OWNR: a computer player

uint32_t crc32(const uint8_t* p, size_t n) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// The 1-based line and column of a character of the text.
void place(const std::string& text, size_t at, DynamicTriggerError& e) {
    at = std::min(at, text.size());
    e.line = 1;
    size_t lineStart = 0;
    for (size_t i = 0; i < at; ++i)
        if (text[i] == '\n') {
            ++e.line;
            lineStart = i + 1;
        }
    e.column = int(at - lineStart) + 1;
}

// --- The map behind LangUMS's chunks ---------------------------------------------------------------------------

struct MapStrings : CHK::STRChunk {
    StringTable& table;
    const std::vector<Location>& locations;
    std::vector<uint32_t> added;
    MapStrings(StringTable& t, const std::vector<Location>& l) : table(t), locations(l) {}
    int InsertString(const std::string& text) override {
        if (text.empty()) return -1;  // no string (an empty slot would be the next text's slot too)
        for (uint32_t id = 1; id <= table.size(); ++id)
            if (table.get(id) == text) return int(id) - 1;
        const uint32_t id = table.add(text);
        added.push_back(id);
        return int(id) - 1;
    }
    // A location's name first (two strings may have the same text).
    int FindString(const std::string& text) override {
        for (const Location& l : locations)
            if (l.nameString && l.nameString <= table.size() && table.get(l.nameString) == text) return int(l.nameString) - 1;
        for (uint32_t id = 1; id <= table.size(); ++id)
            if (table.get(id) == text) return int(id) - 1;
        return -1;
    }
    // A sound file's path: a string with it in any case (the map's names have no case), else a new one.
    int FindSound(const std::string& path) const {
        auto same = [](const std::string& a, const std::string& b) {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                       return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
                   });
        };
        for (uint32_t id = 1; id <= table.size(); ++id)
            if (same(table.get(id), path)) return int(id) - 1;
        return -1;
    }
    int InsertSound(const std::string& path) {
        const int found = FindSound(path);
        return found >= 0 ? found : InsertString(path);
    }
};

struct MapLocations : CHK::MRGNChunk {
    const std::vector<Location>& locations;
    explicit MapLocations(const std::vector<Location>& l) : locations(l) {}
    int FindLocation(unsigned int stringId) override {
        for (size_t i = 0; i < locations.size(); ++i)
            if (locations[i].nameString == stringId) return int(i);
        return -1;
    }
};

// LangUMS's location id (0-based, 63 = Anywhere) of a name; -1: none.
int locationId(MapStrings& strings, MapLocations& locations, const std::string& name) {
    if (name == "AnyLocation") return kAnywhereLocation;
    const int s = strings.FindString(name);
    return s < 0 ? -1 : locations.FindLocation(unsigned(s + 1));
}

// --- What the map's own triggers use -----------------------------------------------------------------------------

struct MapUse {
    std::array<bool, 256> switches{};
    std::set<std::pair<int, int>> counters;  // (player 0-7, unit type)
};

void useCounter(MapUse& u, uint32_t player, uint32_t unit) {
    if (unit >= 228) return;  // the groups: no death counter of their own
    if (player < uint32_t(kPlayersWithCounters)) u.counters.insert({int(player), int(unit)});
    else if (player >= 12)  // a group of players: all of them
        for (int p = 0; p < kPlayersWithCounters; ++p) u.counters.insert({p, int(unit)});
}

MapUse mapUse(const Chk& chk, const std::vector<ClassicTrigger>& triggers) {
    MapUse u;
    for (const ClassicTrigger& t : triggers) {
        for (int i = 0; i < t.conditionCount(); ++i) {
            const ClassicCondition& c = t.conditions[size_t(i)];
            if (c.type == 11) u.switches[c.resource] = true;
            if (c.type == 15 || c.type == 2 || c.type == 3 || c.type == 5) useCounter(u, c.player, c.unit);
        }
        for (int i = 0; i < t.actionCount(); ++i) {
            const ClassicAction& a = t.actions[size_t(i)];
            if (a.type == 13 && a.number < 256) u.switches[a.number] = true;
            if (a.type == 45 || a.type == 44 || a.type == 11 || (a.type >= 22 && a.type <= 25) || a.type == 48)
                useCounter(u, a.player, a.unit);
            if (a.type == 48) useCounter(u, a.number, a.unit);
        }
    }
    if (const Section* swnm = chk.find("SWNM"))
        for (size_t i = 0; i < 256 && i * 4 + 4 <= swnm->data.size(); ++i) {
            uint32_t v;
            std::memcpy(&v, swnm->data.data() + i * 4, 4);
            if (v) u.switches[i] = true;
        }
    for (const Unit& unit : readUnits(chk)) useCounter(u, unit.owner, unit.type);
    return u;
}

// The switches that a block uses (conditions Switch and actions Set switch).
template <typename F>
void forEachSwitch(std::vector<CHK::Trigger>& triggers, F f) {
    for (CHK::Trigger& t : triggers) {
        for (auto& c : t.m_Conditions)
            if (c.m_Condition == CHK::TriggerConditionType::Switch) f(c.m_Arg0);
        for (auto& a : t.m_Actions)
            if (a.m_ActionType == CHK::TriggerActionType::SetSwitch) {
                uint8_t s = uint8_t(a.m_Arg0);
                f(s);
                a.m_Arg0 = s;
            }
    }
}

// --- Direct handlers ---------------------------------------------------------------------------------------------

struct DirectBuild {
    MapStrings& strings;
    MapLocations& locations;
    std::string failure;  // why a handler is not direct ("" when it is)
    const std::function<uint32_t(const std::string&)>* soundLength = nullptr;  // a sound file's length in ms
    // What the handler being built uses: the map's switches (switch(), set_switch()) and sound files (play_sound()).
    std::set<int> switches;
    std::set<std::string> wavs;
};

// The conditions of a handler on `t` (the owner follows LangUMS: the player of a condition that names the current
// player). False when a condition needs the runner.
bool directConditions(const std::vector<const IIRInstruction*>& conds, DirectBuild& b, TriggerBuilder& t, int& owner) {
    if (conds.size() > size_t(kClassicConditions)) {
        b.failure = "a trigger has at most 16 conditions";
        return false;
    }
    auto loc =[&](const std::string& name, int& id) {
        id = name.empty() ? -1 : locationId(b.strings, b.locations, name);
        if (!name.empty() && id < 0) b.failure = "location \"" + name + "\" not found";
        return name.empty() || id >= 0;
    };
    auto own = [&](int player) {
        if (player < 0 || player >= kPlayersWithCounters) return;
        owner = player + 1;
    };
    for (const IIRInstruction* c : conds) {
        int id = -1;
        switch (c->GetType()) {
            case IRInstructionType::BringCond: {
                auto x = (const IRBringCondInstruction*)c;
                if (!loc(x->GetLocationName(), id)) return false;
                own(x->GetPlayerId());
                t.Cond_Bring(x->GetPlayerId(), (CHK::TriggerComparisonType)x->GetComparison(), x->GetUnitId(), unsigned(id), x->GetQuantity());
                break;
            }
            case IRInstructionType::AccumCond: {
                auto x = (const IRAccumCondInstruction*)c;
                own(x->GetPlayerId());
                t.Cond_Accumulate(x->GetPlayerId(), (CHK::TriggerComparisonType)x->GetComparison(), x->GetResourceType(), x->GetQuantity());
                break;
            }
            case IRInstructionType::ScoreCond: {
                auto x = (const IRScoreCondInstruction*)c;
                t.Cond_Score(x->GetPlayerId(), (CHK::TriggerComparisonType)x->GetComparison(), x->GetScoreType(), x->GetQuantity());
                break;
            }
            case IRInstructionType::TimeCond: {
                auto x = (const IRTimeCondInstruction*)c;
                t.Cond_ElapsedTime((CHK::TriggerComparisonType)x->GetComparison(), x->GetQuantity());
                break;
            }
            case IRInstructionType::CmdCond: {
                auto x = (const IRCmdCondInstruction*)c;
                own(x->GetPlayerId());
                t.Cond_Commands(x->GetPlayerId(), (CHK::TriggerComparisonType)x->GetComparison(), x->GetUnitId(), x->GetQuantity());
                break;
            }
            case IRInstructionType::KillCond: {
                auto x = (const IRKillCondInstruction*)c;
                t.Cond_Kills(x->GetPlayerId(), (CHK::TriggerComparisonType)x->GetComparison(), x->GetUnitId(), x->GetQuantity());
                break;
            }
            case IRInstructionType::DeathCond: {
                auto x = (const IRDeathCondInstruction*)c;
                t.Cond_Deaths(x->GetPlayerId(), (CHK::TriggerComparisonType)x->GetComparison(), x->GetUnitId(), x->GetQuantity());
                break;
            }
            case IRInstructionType::CountdownCond: {
                auto x = (const IRCountdownCondInstruction*)c;
                t.Cond_Countdown((CHK::TriggerComparisonType)x->GetComparison(), x->GetTime());
                break;
            }
            case IRInstructionType::OpponentsCond: {
                auto x = (const IROpponentsCondInstruction*)c;
                own(x->GetPlayerId());
                t.Cond_Opponents(x->GetPlayerId(), (CHK::TriggerComparisonType)x->GetComparison(), x->GetQuantity());
                break;
            }
            case IRInstructionType::UserSwitchCond: {  // (StarDraft: the map's own switch)
                auto x = (const IRUserSwitchCondInstruction*)c;
                b.switches.insert(int(x->GetSwitchId()));
                t.Cond_TestSwitch(x->GetSwitchId(), x->IsSet());
                break;
            }
            default:
                b.failure = "a condition needs the program runner";  // value(), the most/least conditions
                return false;
        }
    }
    return true;
}

// One action of a direct handler. `target`: the player that a current-player action is for (-1: all players; kNoTarget:
// not such an action).
using DirectAction = std::function<void(TriggerBuilder&)>;

// An action with a number (a modifier and a literal amount).
template <typename X, typename F>
bool number(const X* x, CHK::TriggerActionState mod, DirectAction& out, DirectBuild& b, F f) {
    if (!x->IsValueLiteral()) {
        b.failure = "a value is known only while the game runs";
        return false;
    }
    out = [=](TriggerBuilder& t) { f(x, mod, t); };
    return true;
}

constexpr int kNoTarget = -100;  // not an action for the current player

bool directAction(const IIRInstruction* in, DirectBuild& b, DirectAction& out, int& target) {
    target = kNoTarget;
    std::string missing;
    auto loc = [&](const std::string& name, bool optional) {
        if (optional && name.empty()) return -1;
        const int id = locationId(b.strings, b.locations, name);
        if (id < 0) missing = name;
        return id;
    };
    auto literal = [&](bool lit) {
        if (!lit) b.failure = "a value is known only while the game runs";
        return lit;
    };
    switch (in->GetType()) {
        case IRInstructionType::Spawn: {
            auto x = (const IRSpawnInstruction*)in;
            if (!literal(x->IsValueLiteral())) return false;
            const int l = loc(x->GetLocationName(), false);
            const int slot = x->GetPropsSlot();
            out = [=](TriggerBuilder& t) { t.Action_CreateUnit(x->GetPlayerId(), x->GetUnitId(), x->GetRegisterId(), unsigned(l), slot); };
            if (slot >= 0) {
                b.failure = "units with properties need the program runner";
                return false;
            }
            break;
        }
        case IRInstructionType::Kill: {
            auto x = (const IRKillInstruction*)in;
            if (!literal(x->IsValueLiteral())) return false;
            const int l = loc(x->GetLocationName(), true);
            out = [=](TriggerBuilder& t) { t.Action_KillUnit(x->GetPlayerId(), x->GetUnitId(), x->GetRegisterId(), l); };
            break;
        }
        case IRInstructionType::Remove: {
            auto x = (const IRRemoveInstruction*)in;
            if (!literal(x->IsValueLiteral())) return false;
            const int l = loc(x->GetLocationName(), true);
            out = [=](TriggerBuilder& t) { t.Action_RemoveUnit(x->GetPlayerId(), x->GetUnitId(), x->GetRegisterId(), l); };
            break;
        }
        case IRInstructionType::Move: {
            auto x = (const IRMoveInstruction*)in;
            if (!literal(x->IsValueLiteral())) return false;
            const int s = loc(x->GetSrcLocationName(), false), d = loc(x->GetDstLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_MoveUnit(x->GetPlayerId(), x->GetUnitId(), x->GetRegisterId(), unsigned(s), unsigned(d)); };
            break;
        }
        case IRInstructionType::Order: {
            auto x = (const IROrderInstruction*)in;
            const int s = loc(x->GetSrcLocationName(), false), d = loc(x->GetDstLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_OrderUnit(x->GetPlayerId(), x->GetUnitId(), x->GetOrder(), unsigned(s), unsigned(d)); };
            break;
        }
        case IRInstructionType::Modify: {
            auto x = (const IRModifyInstruction*)in;
            if (!literal(x->IsValueLiteral())) return false;
            const int l = loc(x->GetLocationName(), false);
            out = [=](TriggerBuilder& t) {
                const unsigned p = x->GetPlayerId(), u = x->GetUnitId(), q = x->GetRegisterId(), a = x->GetAmount();
                switch (x->GetModifyType()) {
                    case ModifyType::HitPoints: t.Action_ModifyUnitHP(p, u, q, a, unsigned(l)); break;
                    case ModifyType::Energy: t.Action_ModifyUnitEnergy(p, u, q, a, unsigned(l)); break;
                    case ModifyType::ShieldPoints: t.Action_ModifyUnitSP(p, u, q, a, unsigned(l)); break;
                    case ModifyType::HangarCount: t.Action_ModifyUnitHangar(p, u, q, a, unsigned(l)); break;
                }
            };
            break;
        }
        case IRInstructionType::Give: {
            auto x = (const IRGiveInstruction*)in;
            if (!literal(x->IsValueLiteral())) return false;
            const int l = loc(x->GetLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_GiveUnits(x->GetSrcPlayerId(), x->GetDstPlayerId(), x->GetUnitId(), x->GetRegisterId(), unsigned(l)); };
            break;
        }
        case IRInstructionType::MoveLoc: {
            auto x = (const IRMoveLocInstruction*)in;
            const int s = loc(x->GetSrcLocationName(), false), d = loc(x->GetDstLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_MoveLocation(x->GetPlayerId(), x->GetUnitId(), unsigned(s), unsigned(d)); };
            break;
        }
        case IRInstructionType::SetResource: return number((const IRSetResourceInstruction*)in, CHK::TriggerActionState::SetTo, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetResources(x->GetPlayerId(), x->GetRegisterId(), mod, x->GetResourceType()); });
        case IRInstructionType::IncResource: return number((const IRIncResourceInstruction*)in, CHK::TriggerActionState::Add, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetResources(x->GetPlayerId(), x->GetRegisterId(), mod, x->GetResourceType()); });
        case IRInstructionType::DecResource: return number((const IRDecResourceInstruction*)in, CHK::TriggerActionState::Subtract, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetResources(x->GetPlayerId(), x->GetRegisterId(), mod, x->GetResourceType()); });
        case IRInstructionType::SetScore: return number((const IRSetScoreInstruction*)in, CHK::TriggerActionState::SetTo, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetScore(x->GetPlayerId(), x->GetRegisterId(), mod, x->GetScoreType()); });
        case IRInstructionType::IncScore: return number((const IRIncScoreInstruction*)in, CHK::TriggerActionState::Add, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetScore(x->GetPlayerId(), x->GetRegisterId(), mod, x->GetScoreType()); });
        case IRInstructionType::DecScore: return number((const IRDecScoreInstruction*)in, CHK::TriggerActionState::Subtract, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetScore(x->GetPlayerId(), x->GetRegisterId(), mod, x->GetScoreType()); });
        case IRInstructionType::SetDeaths: return number((const IRSetDeathsInstruction*)in, CHK::TriggerActionState::SetTo, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetDeaths(x->GetPlayerId(), x->GetUnitId(), x->GetRegisterId(), mod); });
        case IRInstructionType::IncDeaths: return number((const IRIncDeathsInstruction*)in, CHK::TriggerActionState::Add, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetDeaths(x->GetPlayerId(), x->GetUnitId(), x->GetRegisterId(), mod); });
        case IRInstructionType::DecDeaths: return number((const IRDecDeathsInstruction*)in, CHK::TriggerActionState::Subtract, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetDeaths(x->GetPlayerId(), x->GetUnitId(), x->GetRegisterId(), mod); });
        case IRInstructionType::SetCountdown: return number((const IRSetCountdownInstruction*)in, CHK::TriggerActionState::SetTo, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetCountdown(x->GetRegisterId(), mod); });
        case IRInstructionType::AddCountdown: return number((const IRAddCountdownInstruction*)in, CHK::TriggerActionState::Add, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetCountdown(x->GetRegisterId(), mod); });
        case IRInstructionType::SubCountdown: return number((const IRSubCountdownInstruction*)in, CHK::TriggerActionState::Subtract, out, b, [](auto x, auto mod, TriggerBuilder& t) { t.Action_SetCountdown(x->GetRegisterId(), mod); });
        case IRInstructionType::SetDoodad: {
            auto x = (const IRSetDoodadInstruction*)in;
            const int l = loc(x->GetLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_SetDoodadState(x->GetPlayerId(), x->GetUnitId(), x->GetState(), unsigned(l)); };
            break;
        }
        case IRInstructionType::SetInvincible: {
            auto x = (const IRSetInvincibleInstruction*)in;
            const int l = loc(x->GetLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_SetInvincibility(x->GetPlayerId(), x->GetUnitId(), x->GetState(), unsigned(l)); };
            break;
        }
        // Actions for the current player: the trigger's owner must be that player.
        case IRInstructionType::DisplayMsg: {
            auto x = (const IRDisplayMsgInstruction*)in;
            target = x->GetPlayerId();
            const unsigned s = unsigned(b.strings.InsertString(x->GetMessage()));
            out = [=](TriggerBuilder& t) { t.Action_DisplayMsg(s); };
            break;
        }
        case IRInstructionType::SetObj: {
            auto x = (const IRSetObjInstruction*)in;
            target = x->GetPlayerId();
            const unsigned s = unsigned(b.strings.InsertString(x->GetText()));
            out = [=](TriggerBuilder& t) { t.Action_SetMissionObjectives(s); };
            break;
        }
        case IRInstructionType::PauseCountdown: {
            const bool unpause = ((const IRPauseCountdownInstruction*)in)->IsUnpause();
            out = [=](TriggerBuilder& t) { unpause ? t.Action_UnpauseCountdown() : t.Action_PauseCountdown(); };
            break;
        }
        case IRInstructionType::MuteUnitSpeech: {
            const bool unmute = ((const IRMuteUnitSpeechInstruction*)in)->IsUnmute();
            out = [=](TriggerBuilder& t) { unmute ? t.Action_UnmuteUnitSpeech() : t.Action_MuteUnitSpeech(); };
            break;
        }
        case IRInstructionType::PauseGame: {
            const bool unpause = ((const IRPauseGameInstruction*)in)->IsUnpause();
            out = [=](TriggerBuilder& t) { unpause ? t.Action_UnpauseGame() : t.Action_PauseGame(); };
            break;
        }
        case IRInstructionType::NextScen: {
            const unsigned s = unsigned(b.strings.InsertString(((const IRNextScenInstruction*)in)->GetName()));
            out = [=](TriggerBuilder& t) { t.Action_SetNextScenario(s); };
            break;
        }
        case IRInstructionType::EndGame: {
            auto x = (const IREndGameInstruction*)in;
            target = x->GetPlayerId();
            const EndGameType type = x->GetEndGameType();
            out = [=](TriggerBuilder& t) {
                if (type == EndGameType::Victory) t.Action_Victory();
                else if (type == EndGameType::Defeat) t.Action_Defeat();
                else t.Action_Draw();
            };
            break;
        }
        case IRInstructionType::CenterView: {
            auto x = (const IRCenterViewInstruction*)in;
            target = x->GetPlayerId();
            const int l = loc(x->GetLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_CenterView(unsigned(l + 1)); };
            break;
        }
        case IRInstructionType::Ping: {
            auto x = (const IRPingInstruction*)in;
            target = x->GetPlayerId();
            const int l = loc(x->GetLocationName(), false);
            out = [=](TriggerBuilder& t) { t.Action_Ping(unsigned(l + 1)); };
            break;
        }
        case IRInstructionType::Talk: {
            auto x = (const IRTalkInstruction*)in;
            target = x->GetPlayerId();
            out = [=](TriggerBuilder& t) { t.Action_TalkingPortrait(x->GetUnitId(), x->GetTime()); };
            break;
        }
        case IRInstructionType::AIScript: {
            auto x = (const IRAIScriptInstruction*)in;
            target = x->GetPlayerId();
            const int l = loc(x->GetLocationName(), true);
            out = [=](TriggerBuilder& t) { t.Action_RunAIScript(x->GetPlayerId(), x->GetScriptName(), l); };
            break;
        }
        case IRInstructionType::SetAlly: {
            auto x = (const IRSetAllyInstruction*)in;
            target = x->GetPlayerId();
            out = [=](TriggerBuilder& t) { t.Action_SetAllianceStatus(x->GetPlayerId(), x->GetTargetPlayerId(), x->GetAllianceStatus()); };
            break;
        }
        case IRInstructionType::SetUserSw: {  // (StarDraft: the map's own switch)
            auto x = (const IRSetUserSwInstruction*)in;
            b.switches.insert(int(x->GetSwitchId()));
            out = [=](TriggerBuilder& t) { t.Action_SetSwitch(x->GetSwitchId(), x->GetState()); };
            break;
        }
        case IRInstructionType::PlayWAV: {
            auto x = (const IRPlayWAVInstruction*)in;
            target = x->GetPlayerId();
            const unsigned s = unsigned(b.strings.InsertSound("staredit\\wav\\" + x->GetWavName()));
            const unsigned ms = b.soundLength && *b.soundLength ? (*b.soundLength)(x->GetWavName()) : 0;
            b.wavs.insert(x->GetWavName());
            out = [=](TriggerBuilder& t) { t.Action_PlayWAV(s, ms); };
            break;
        }
        case IRInstructionType::Leaderboard: {  // (as the runner writes it: in the trigger's own actions)
            auto x = (const IRLeaderboardInstruction*)in;
            const unsigned s = unsigned(b.strings.InsertString(x->GetText()));
            const int q = x->GetGoalQuantity();
            const int l = x->GetLeaderboardType() == LeaderboardType::ControlAtLocation ? loc(x->GetLocationName(), false) : -1;
            out = [=](TriggerBuilder& t) {
                const unsigned u = x->GetUnitId();
                switch (x->GetLeaderboardType()) {
                    case LeaderboardType::Control:
                        if (q > 0) t.Action_LeaderboardGoalControl(s, u, unsigned(q));
                        else t.Action_LeaderboardControl(s, u);
                        break;
                    case LeaderboardType::ControlAtLocation:
                        if (q > 0) t.Action_LeaderboardGoalControlAtLocation(s, u, unsigned(l), unsigned(q));
                        else t.Action_LeaderboardControlAtLocation(s, u, unsigned(l));
                        break;
                    case LeaderboardType::Greed: t.Action_LeaderboardGreed(s); break;
                    case LeaderboardType::Kills:
                        if (q > 0) t.Action_LeaderboardGoalKills(s, u, unsigned(q));
                        else t.Action_LeaderboardKills(s, u);
                        break;
                    case LeaderboardType::Points:
                        if (q > 0) t.Action_LeaderboardGoalPoints(s, x->GetScoreType(), unsigned(q));
                        else t.Action_LeaderboardPoints(s, x->GetScoreType());
                        break;
                    case LeaderboardType::Resources:
                        if (q > 0) t.Action_LeaderboardGoalResources(s, x->GetResourceType(), unsigned(q));
                        else t.Action_LeaderboardResources(s, x->GetResourceType());
                        break;
                }
            };
            break;
        }
        case IRInstructionType::LeaderboardCpu: {
            auto x = (const IRLeaderboardCpuInstruction*)in;
            out = [=](TriggerBuilder& t) { t.Action_LeaderboardShowComputerPlayers(x->GetState()); };
            break;
        }
        default:
            b.failure = "\"" + in->DebugDump() + "\" needs the program runner";
            return false;
    }
    if (!missing.empty()) {
        b.failure = "location \"" + missing + "\" not found";
        return false;
    }
    return true;
}

// A handler compiled on its own: its conditions and its body as LangUMS's IR (each from a small program of its own).
struct DirectHandler {
    std::unique_ptr<IRCompiler> conds, body;
    std::vector<const IIRInstruction*> conditions, actions;
};

std::shared_ptr<IASTNode> mainFunction(unsigned at, const std::shared_ptr<IASTNode>& body) {
    auto fn = std::make_shared<ASTFunctionDeclaration>("main", std::vector<std::string>{}, at);
    fn->AddChild(body ? body : std::make_shared<ASTBlockStatement>(at));
    return fn;
}

// The handler's IR, or false (with the reason) when it needs the runner. `functions`: the program's functions (not
// main), which the handler can run; `program` their parent, as before.
bool directHandler(const std::shared_ptr<IASTNode>& node, const std::vector<std::shared_ptr<IASTNode>>& functions, IASTNode* program,
                   DirectHandler& h, std::string& why) {
    auto decl = std::static_pointer_cast<ASTEventDeclaration>(node);
    const unsigned at = decl->GetCharIndex();
    bool ok = true;
    try {
        auto unit = std::make_shared<IASTNode>(at, ASTNodeType::Unit);
        auto ev = std::make_shared<ASTEventDeclaration>(at);
        for (unsigned i = 0; i < decl->GetConditionsCount(); ++i) ev->AddChild(decl->GetCondition(int(i)));
        ev->AddChild(std::make_shared<ASTBlockStatement>(at));
        unit->AddChild(ev);
        unit->AddChild(mainFunction(at, nullptr));
        h.conds = std::make_unique<IRCompiler>();
        h.conds->Compile(unit);
        auto bodyUnit = std::make_shared<IASTNode>(at, ASTNodeType::Unit);
        bodyUnit->AddChild(mainFunction(at, decl->GetBody()));
        for (const auto& f : functions) bodyUnit->AddChild(f);
        h.body = std::make_unique<IRCompiler>();
        h.body->Compile(bodyUnit);
        h.body->Optimize();
    } catch (const std::exception& e) {
        why = e.what();
        ok = false;
    } catch (...) {
        why = "the handler does not compile on its own";
        ok = false;
    }
    // The children's parent is the handler again, and the functions' the program (the small programs borrowed them).
    for (size_t i = 0; i < decl->GetChildCount(); ++i) decl->SetChild(i, decl->GetChild(i));
    for (size_t i = 0; program && i < program->GetChildCount(); ++i) program->SetChild(i, program->GetChild(i));
    if (!ok) return false;
    const auto& ci = h.conds->GetInstructions();
    for (size_t i = 0; i < ci.size(); ++i)
        if (ci[i]->GetType() == IRInstructionType::Event) {
            const unsigned n = ((IREventInstruction*)ci[i].get())->GetConditionsCount();
            for (unsigned k = 1; k <= n && i + k < ci.size(); ++k) h.conditions.push_back(ci[i + k].get());
            break;
        }
    const auto& bi = h.body->GetInstructions();
    for (size_t i = 0; i < bi.size(); ++i) {
        const auto type = bi[i]->GetType();
        if (type == IRInstructionType::ChkPlayers || type == IRInstructionType::Nop) continue;
        if (type == IRInstructionType::Jmp && i + 1 == bi.size()) continue;  // main's end
        h.actions.push_back(bi[i].get());
    }
    return !h.conditions.empty();
}

// Is main() only `poll_events()` (in `while (true)` loops)? Then the runner is not needed when every handler is direct.
bool trivialStatements(const std::shared_ptr<IASTNode>& block);
bool trivialStatement(const std::shared_ptr<IASTNode>& s) {
    if (s->GetType() == ASTNodeType::FunctionCall && ((ASTFunctionCall*)s.get())->GetFunctionName() == "poll_events") return true;
    if (s->GetType() == ASTNodeType::WhileStatement) {
        auto w = (ASTWhileStatement*)s.get();
        const auto& e = w->GetExpression();
        return e && e->GetType() == ASTNodeType::NumberLiteral && ((ASTNumberLiteral*)e.get())->GetValue() != 0 && trivialStatements(w->GetBody());
    }
    return false;
}
bool trivialStatements(const std::shared_ptr<IASTNode>& block) {
    if (!block) return true;
    for (const auto& s : block->GetChildren())
        if (!trivialStatement(s)) return false;
    return true;
}

// The bytes of triggers.
Bytes triggerBytes(const std::vector<CHK::Trigger>& t) {
    Bytes b(t.size() * sizeof(CHK::Trigger));
    if (!t.empty()) std::memcpy(b.data(), t.data(), b.size());
    return b;
}

std::vector<ClassicTrigger> decode(const Bytes& b) {
    Chk c;
    c.set("TRIG", b);
    return readClassicTriggers(c).triggers;
}

std::mutex compileMutex;  // LangUMS keeps its register map and address map in globals

}  // namespace

// --- The fingerprint's text form -----------------------------------------------------------------------------------

std::string DynamicTriggerOutput::text() const {
    std::ostringstream o;
    o << "dynamic-triggers 1\nfirst " << first << "\ncount " << count << "\ncrc " << crc << "\nstrings";
    for (uint32_t s : strings) o << ' ' << s;
    o << "\ncuwp";
    for (int s : cuwpSlots) o << ' ' << s;
    o << "\nwav";
    for (int s : wavSlots) o << ' ' << s;
    o << "\nswitches";
    for (int s : switches) o << ' ' << s;
    o << "\ndeaths";
    for (const auto& d : deathCounters) o << ' ' << d.first << ':' << d.second;
    o << "\n";
    return o.str();
}

bool DynamicTriggerOutput::parse(const std::string& text, DynamicTriggerOutput& out) {
    out = {};
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line.rfind("dynamic-triggers 1", 0) != 0) return false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream l(line);
        std::string key;
        l >> key;
        if (key == "first") l >> out.first;
        else if (key == "count") l >> out.count;
        else if (key == "crc") l >> out.crc;
        else if (key == "strings") for (uint32_t v; l >> v;) out.strings.push_back(v);
        else if (key == "cuwp") for (int v; l >> v;) out.cuwpSlots.push_back(v);
        else if (key == "wav") for (int v; l >> v;) out.wavSlots.push_back(v);
        else if (key == "switches") for (int v; l >> v;) out.switches.push_back(v);
        else if (key == "deaths")
            for (std::string v; l >> v;) {
                const size_t c = v.find(':');
                if (c == std::string::npos) return false;
                out.deathCounters.push_back({std::atoi(v.substr(0, c).c_str()), std::atoi(v.substr(c + 1).c_str())});
            }
        else if (l.fail()) return false;
    }
    return true;
}

// --- Remove and compile ----------------------------------------------------------------------------------------------

bool removeDynamicTriggers(Chk& chk, const DynamicTriggerOutput& previous, std::string& error) {
    ClassicTriggers t = readClassicTriggers(chk);
    const size_t first = previous.first, count = previous.count;
    if (first + count != t.triggers.size()) {
        error = "the map's last triggers are not the dynamic triggers of the last compile (another editor moved or changed "
                "them); nothing was removed";
        return false;
    }
    ClassicTriggers block{{t.triggers.begin() + long(first), t.triggers.end()}, {}};
    const Bytes bytes = encodeClassicTriggers(block);
    if (crc32(bytes.data(), bytes.size()) != previous.crc) {
        error = "the dynamic triggers in the map were changed outside StarDraft; nothing was removed";
        return false;
    }
    Chk work = chk;
    t.triggers.resize(first);
    writeClassicTriggers(work, t);
    // Unit property slots and sound entries that the block took.
    if (Section* upus = work.find("UPUS"))
        for (int s : previous.cuwpSlots)
            if (s >= 0 && size_t(s) < upus->data.size()) upus->data[size_t(s)] = 0;
    if (Section* upr = work.find("UPRP"))
        for (int s : previous.cuwpSlots)
            if (s >= 0 && size_t(s + 1) * 20 <= upr->data.size()) std::fill_n(upr->data.begin() + long(s) * 20, 20, uint8_t(0));
    if (Section* wav = work.find("WAV "))
        for (int s : previous.wavSlots)
            if (s >= 0 && size_t(s + 1) * 4 <= wav->data.size()) std::fill_n(wav->data.begin() + long(s) * 4, 4, uint8_t(0));
    // Strings that nothing else uses now.
    std::set<uint32_t> used;
    for (const StringUse& u : mapStringUses(work)) used.insert(u.id);
    StringTable strings = StringTable::read(work);
    for (uint32_t id : previous.strings)
        if (id >= 1 && id <= strings.size() && !used.count(id)) strings.set(id, "");
    strings.write(work);
    chk = std::move(work);
    return true;
}

std::string dynamicTriggersText(const Chk& chk, size_t first, size_t count, const std::function<std::string(uint32_t)>& unitName) {
    const std::vector<ClassicTrigger> t = readClassicTriggers(chk).triggers;
    const StringTable strings = StringTable::read(chk);
    const std::vector<Location> locs = readLocations(chk);
    Bytes swnm;
    if (const Section* s = chk.find("SWNM")) swnm = s->data;
    ClassicNames names;
    names.unit = unitName ? unitName : [](uint32_t v) { return v < std::size(CHK::UnitsByName) ? CHK::UnitsByName[v] : std::string(); };
    names.location = [&](uint32_t v) {
        if (v < 1 || v > locs.size()) return std::string();
        const uint16_t s = locs[v - 1].nameString;
        return s && s <= strings.size() ? strings.get(s) : std::string();
    };
    names.string = [&](uint32_t v) { return v >= 1 && v <= strings.size() ? strings.get(v) : std::string(); };
    names.switchName = [&](uint32_t v) {
        uint32_t id = 0;
        if (size_t(v) * 4 + 4 <= swnm.size()) std::memcpy(&id, swnm.data() + v * 4, 4);
        return id && id <= strings.size() ? strings.get(id) : std::string();
    };
    names.force = [](uint32_t) { return std::string(); };
    std::string out;
    for (size_t i = first; i < first + count && i < t.size(); ++i) {
        std::string players;
        for (int g = 0; g < kClassicGroups; ++g)
            if (t[i].runsFor(g)) players += (players.empty() ? "" : ", ") + classicPlayerName(uint32_t(g), names);
        out += "Trigger " + std::to_string(i + 1) + " (players: " + (players.empty() ? "none" : players) + ")\n  Conditions:\n";
        for (int k = 0; k < t[i].conditionCount(); ++k) out += "    " + classicConditionText(t[i].conditions[size_t(k)], names) + "\n";
        out += "  Actions:\n";
        for (int k = 0; k < t[i].actionCount(); ++k) out += "    " + classicActionText(t[i].actions[size_t(k)], names) + "\n";
    }
    return out;
}

bool dynamicTriggersEudProjectMap(const std::filesystem::path& map) {
    std::error_code ec;
    const std::filesystem::path target = std::filesystem::weakly_canonical(map, ec);
    for (std::filesystem::path dir = target.parent_path(); !dir.empty(); dir = dir.parent_path()) {
        if (std::filesystem::exists(dir / EudProject::kFileName, ec)) {
            EudProject pr;
            std::string err;
            if (pr.open(dir, err) && std::filesystem::weakly_canonical(pr.inputMap(), ec) == target) return true;
        }
        if (dir == dir.parent_path()) break;
    }
    return false;
}

std::vector<int> dynamicTimerCounters(const Chk& chk) {
    const MapUse use = mapUse(chk, readClassicTriggers(chk).triggers);
    std::vector<int> units;
    for (CHK::UnitType u : CHK::UnusedUnitTypes) units.push_back(int(u));
    std::sort(units.begin(), units.end());
    std::vector<int> out;
    for (int u : units)
        if (!use.counters.count({kTriggerOwner - 1, u})) out.push_back(u);
    return out;
}

static bool compileImpl(Chk& chk, const std::string& source, const DynamicTriggerOutput* previous,
                        const DynamicTriggerOptions& options, DynamicTriggerResult& out, DynamicTriggerError& error) {
    if (options.eudProject) {
        error.message = "dynamic triggers are for classic maps; this map belongs to an EUD project";
        return false;
    }
    std::lock_guard<std::mutex> lock(compileMutex);

    Chk work = chk;
    if (previous && previous->count > 0) {
        std::string err;
        if (!removeDynamicTriggers(work, *previous, err)) {
            error.message = err;
            return false;
        }
    }
    ClassicTriggers classic = readClassicTriggers(work);
    out.classicTriggers = int(classic.triggers.size());
    const MapUse use = mapUse(work, classic.triggers);

    StringTable stringTable = StringTable::read(work);
    const std::vector<Location> locs = readLocations(work);
    MapStrings strings(stringTable, locs);
    MapLocations locations(locs);

    // Parse.
    std::string text;
    Parser parser;
    std::shared_ptr<IASTNode> ast;
    try {
        Preprocessor pre("");
        text = pre.Process(source + "\n");
        ast = std::shared_ptr<IASTNode>(parser.Parse(text));
        ast = ASTOptimizer().Process(ast);
    } catch (const ParserException& e) {
        error.message = e.what();
        place(parser.GetSourceBuffer(), size_t(e.GetCharPosition()), error);
        return false;
    } catch (const TemplateInstantiatorException& e) {
        error.message = e.what();
        if (e.GetASTNode()) place(parser.GetSourceBuffer(), e.GetASTNode()->GetCharIndex(), error);
        return false;
    } catch (const std::exception& e) {
        error.message = e.what();
        return false;
    } catch (const char* e) {
        error.message = e;
        return false;
    }
    const std::string& buffer = parser.GetSourceBuffer();

    // Direct handlers.
    std::vector<CHK::Trigger> direct;
    std::vector<std::pair<size_t, size_t>> links;  // (trigger, action) of the link switches to give numbers
    std::vector<std::shared_ptr<IASTNode>> keep;
    bool directForOwner = false;  // a direct trigger that Player 8 owns
    DirectBuild build{strings, locations, {}};
    build.soundLength = &options.soundLength;
    std::set<int> userSwitches;        // the map's switches that the direct triggers use (not for the runner)
    std::set<std::string> directWavs;  // sound files that the direct triggers play
    // The program's functions (not main): a direct handler can run them (LangUMS puts their actions in their place).
    std::vector<std::shared_ptr<IASTNode>> functions;
    for (const auto& node : ast->GetChildren())
        if (node->GetType() == ASTNodeType::FunctionDeclaration && ((ASTFunctionDeclaration*)node.get())->GetName() != "main") functions.push_back(node);
    const auto lineOf = [&](const std::shared_ptr<IASTNode>& node) {
        DynamicTriggerError e;
        place(buffer, node->GetCharIndex(), e);
        return e.line;
    };
    // A handler as direct triggers; false (and why) when it needs the runner.
    const auto directOne = [&](const std::shared_ptr<IASTNode>& node, bool preserve, const std::vector<int>& owners, std::string& reason) -> bool {
        DirectHandler h;
        std::string why;
        bool ok = directHandler(node, functions, ast.get(), h, why);
        int owner = -1, target = -2;
        std::vector<DirectAction> actions;
        TriggerBuilder conditions(-1, nullptr, kTriggerOwner);
        build.failure.clear();
        build.switches.clear(), build.wavs.clear();
        if (ok) ok = directConditions(h.conditions, build, conditions, owner);
        size_t failedAt = 0;
        for (size_t i = 0; ok && i < h.actions.size(); ++i) {
            DirectAction a;
            int t = kNoTarget;
            failedAt = i;
            ok = directAction(h.actions[i], build, a, t);
            if (!ok) break;
            if (t != kNoTarget && !owners.empty()) {
                // A current-player action with the handler's players: only for exactly those players (one player or
                // one group), as a classic trigger's action for the current player.
                if (owners.size() != 1 || owners[0] != t) {
                    build.failure = "an action for the current player names another player than the trigger's players";
                    ok = false;
                    break;
                }
            } else if (t != kNoTarget) {
                // A current-player action: one player for the whole handler, and the owner's when it has one.
                if (t < 0 || t >= kPlayersWithCounters || (target != -2 && target != t) || (owner > 0 && owner != t + 1)) {
                    build.failure = "an action for the current player names another player than the trigger's";
                    ok = false;
                    break;
                }
                target = t;
            }
            actions.push_back(std::move(a));
        }
        if (!ok) {
            // The reason that the runner is needed: a value of the game (a variable: LangUMS's register name) in
            // place of LangUMS's words; a current-player mismatch only when no later action needs the runner anyway.
            if (build.failure.find("for the current player") != std::string::npos)
                for (size_t i = failedAt + 1; i < h.actions.size(); ++i) {
                    DirectAction a;
                    int t = kNoTarget;
                    const std::string mismatch = build.failure;
                    build.failure.clear();
                    if (!directAction(h.actions[i], build, a, t) && !build.failure.empty()) break;
                    build.failure = mismatch;
                }
            reason = build.failure.empty() ? why : build.failure;
            if (const size_t at = reason.find("Invalid register name \""); at != std::string::npos)
                reason = "it uses the variable " + reason.substr(at + 22) + ", whose value is known only while the game runs";
            return false;
        }
        userSwitches.insert(build.switches.begin(), build.switches.end());
        directWavs.insert(build.wavs.begin(), build.wavs.end());
        if (!owners.empty()) owner = owners[0] < kPlayersWithCounters ? owners[0] + 1 : kTriggerOwner;  // (the mask follows below)
        else if (owner < 0) owner = target >= 0 ? target + 1 : kTriggerOwner;
        directForOwner = directForOwner || (owners.empty() && owner == kTriggerOwner);
        // A trigger holds 63 actions here (LangUMS's builder keeps the last slot free): Preserve, then the actions. More
        // go on in the next part, linked by a switch (Set at the end of a part; its condition and Clear at the start of
        // the next).
        const size_t perTrigger = 63;
        size_t at = 0;
        bool firstPart = true;
        do {
            TriggerBuilder part = firstPart ? conditions : TriggerBuilder(-1, nullptr, uint8_t(owner));
            part.SetOwner(uint8_t(owner));
            if (!firstPart) {
                part.Cond_TestSwitch(0, true);
                part.Action_SetSwitch(0, CHK::TriggerActionState::ClearSwitch);
                links.push_back({direct.size(), size_t(-1)});  // its condition 0 and its Clear
            }
            size_t room = perTrigger - part.GetActionCount();
            if (actions.size() - at > room) --room;  // the link
            const size_t end = std::min(actions.size(), at + room);
            for (; at < end; ++at) actions[at](part);
            const bool more = at < actions.size();
            if (more) {
                part.Action_SetSwitch(0, CHK::TriggerActionState::SetSwitch);
                links.push_back({direct.size(), size_t(part.GetActionCount() - 1)});
            }
            for (CHK::Trigger t : part.GetTriggers()) {
                // LangUMS's builder starts each trigger with Preserve trigger: without preserve() it goes, and the
                // trigger runs once, as a classic trigger does.
                if (!preserve) {
                    std::memmove(&t.m_Actions[0], &t.m_Actions[1], sizeof(t.m_Actions) - sizeof(t.m_Actions[0]));
                    t.m_Actions[63] = {};
                }
                if (!owners.empty()) {
                    std::fill(std::begin(t.m_ExecutionMask), std::end(t.m_ExecutionMask), uint8_t(0));
                    for (int o : owners) t.m_ExecutionMask[o] = 1;
                }
                direct.push_back(t);
            }
            if (!preserve && more) --links.back().second;  // (the link's action moved up by one)
            firstPart = false;
        } while (at < actions.size());
        ++out.directHandlers;
        return true;
    };
    // main(): its statements before its loop of poll_events() as a direct trigger (Always, runs once, first) when they
    // can be; then main() is only its loop, and needs no runner when every handler is direct.
    for (const auto& node : ast->GetChildren()) {
        if (!options.direct || node->GetType() != ASTNodeType::FunctionDeclaration || ((ASTFunctionDeclaration*)node.get())->GetName() != "main") continue;
        const std::shared_ptr<IASTNode> body = node->GetChildCount() ? node->GetChild(0) : nullptr;
        if (!body || body->GetType() != ASTNodeType::BlockStatement) break;
        const std::vector<std::shared_ptr<IASTNode>> statements = body->GetChildren();
        size_t tail = statements.size();
        while (tail > 0 && trivialStatement(statements[tail - 1])) --tail;
        if (tail == 0) break;
        const unsigned at = node->GetCharIndex();
        auto ev = std::make_shared<ASTEventDeclaration>(at);
        auto always = std::make_shared<ASTEventCondition>("elapsed_time", at);
        always->AddChild(std::make_shared<ASTIdentifier>("AtLeast", at));
        always->AddChild(std::make_shared<ASTNumberLiteral>(0, at));
        ev->AddChild(always);
        auto start = std::make_shared<ASTBlockStatement>(at);
        for (size_t k = 0; k < tail; ++k) start->AddChild(statements[k]);
        ev->AddChild(start);
        std::string reason;
        if (directOne(ev, false, {}, reason)) {
            body->RemoveChildren();
            for (size_t k = tail; k < statements.size(); ++k) body->AddChild(statements[k]);
        } else {
            for (size_t k = 0; k < body->GetChildCount(); ++k) body->SetChild(k, body->GetChild(k));  // (their parent again)
            out.warnings.push_back("line " + std::to_string(lineOf(node)) + ": On map start goes through the program runner (" + reason + ")");
        }
        break;
    }
    for (const auto& node : ast->GetChildren()) {
        // preserve() (StarDraft's word): the handler's trigger has Preserve trigger. Only for a direct handler; the
        // runner's handlers run each time their conditions are true.
        // players(...) (StarDraft's word too): the players that run the handler's triggers, as a classic trigger's
        // players (game ids: Player1 to Player8 0-7, AllPlayers 17, Force1 to Force4 18-21); none: chosen as above.
        bool preserve = false;
        std::vector<int> owners;
        if (node->GetType() == ASTNodeType::EventDeclaration) {
            const auto& body = std::static_pointer_cast<ASTEventDeclaration>(node)->GetBody();
            for (size_t i = body->GetChildCount(); i-- > 0;) {
                const auto& st = body->GetChild(i);
                if (st->GetType() != ASTNodeType::FunctionCall) continue;
                const std::string& fn = ((ASTFunctionCall*)st.get())->GetFunctionName();
                if (fn == "preserve" && st->GetChildCount() == 0) {
                    body->RemoveChild(i);
                    preserve = true;
                } else if (fn == "players") {
                    for (const auto& arg : st->GetChildren()) {
                        int id = -1;
                        if (arg->GetType() == ASTNodeType::Identifier)
                            for (int k = 0; k < int(std::size(CHK::PlayersByName)); ++k)
                                if ((k < kPlayersWithCounters || (k >= 17 && k <= 21)) && CHK::PlayersByName[k] == ((ASTIdentifier*)arg.get())->GetName()) id = k;
                        if (id < 0) {
                            error.message = "players() takes Player1 to Player8, AllPlayers and Force1 to Force4";
                            place(buffer, st->GetCharIndex(), error);
                            return false;
                        }
                        owners.push_back(id);
                    }
                    if (st->GetChildCount() == 0) {
                        error.message = "players() needs a player";
                        place(buffer, st->GetCharIndex(), error);
                        return false;
                    }
                    body->RemoveChild(i);
                }
            }
            std::sort(owners.begin(), owners.end());
            owners.erase(std::unique(owners.begin(), owners.end()), owners.end());
        }
        if (!options.direct || node->GetType() != ASTNodeType::EventDeclaration) {
            keep.push_back(node);
            continue;
        }
        std::string reason;
        if (!directOne(node, preserve, owners, reason)) {
            keep.push_back(node);
            out.warnings.push_back("line " + std::to_string(lineOf(node)) + ": the handler goes through the program runner (" + reason + ")");
        }
    }
    out.directTriggers = int(direct.size());

    // The runner: what is left.
    bool runner = false;
    // (the program's other functions run only where main() or a handler of the runner calls them)
    for (const auto& node : keep) {
        if (node->GetType() == ASTNodeType::EventDeclaration) runner = true;
        if (node->GetType() == ASTNodeType::FunctionDeclaration) {
            auto fn = (ASTFunctionDeclaration*)node.get();
            if (fn->GetName() == "main" && !trivialStatements(fn->GetChild(0))) runner = true;
        }
    }
    std::vector<CHK::Trigger> generated;
    CHK::UPRPChunk uprp;
    CHK::UPUSChunk upus;
    if (const Section* s = work.find("UPRP")) std::memcpy(uprp.m_Slots.data(), s->data.data(), std::min(s->data.size(), sizeof(uprp.m_Slots)));
    if (const Section* s = work.find("UPUS")) std::memcpy(upus.m_Used.data(), s->data.data(), std::min(s->data.size(), upus.m_Used.size()));
    const auto usedBefore = upus.m_Used;
    std::set<std::string> wavNames;
    if (runner) {
        ast->RemoveChildren();
        for (const auto& node : keep) ast->AddChild(node);
        // The runner's handlers: each has a switch of its own after LangUMS's reserved ones (a switch is a byte), and its
        // trigger adds the events condition to the handler's (16 at most).
        int events = 0;
        for (const auto& node : keep) {
            if (node->GetType() != ASTNodeType::EventDeclaration) continue;
            ++events;
            if (((ASTEventDeclaration*)node.get())->GetConditionsCount() >= unsigned(kClassicConditions)) {
                error.message = "an event handler of the program runner has at most 15 conditions";
                place(buffer, node->GetCharIndex(), error);
                return false;
            }
        }
        if (int(Switch_ReservedEnd) + events > 256) {
            error.message = "the program runner has room for " + std::to_string(256 - int(Switch_ReservedEnd)) + " event handlers, not " +
                            std::to_string(events);
            return false;
        }
        IRCompiler ir;
        CHK::TRIGChunk trig;
        CHK::File file;
        file.SetChunk(CHK::ChunkType::STR, &strings);
        file.SetChunk(CHK::ChunkType::MRGN, &locations);
        file.SetChunk(CHK::ChunkType::UPRP, &uprp);
        file.SetChunk(CHK::ChunkType::UPUS, &upus);
        file.SetChunk(CHK::ChunkType::TRIG, &trig);
        try {
            ir.Compile(ast);
            ir.Optimize();
            // The map's own switches (switch(), set_switch()): only in a direct handler.
            for (const auto& in : ir.GetInstructions())
                if (in->GetType() == IRInstructionType::UserSwitchCond || in->GetType() == IRInstructionType::SetUserSw)
                    throw IRCompilerException("switch() and set_switch() work only in a handler whose values are all known when it builds "
                                              "(not in the program runner)",
                                              in->GetASTNode());
            for (const auto& in : ir.GetInstructions()) {
                if (!options.soundLength) break;
                if (in->GetType() == IRInstructionType::PlayWAV) {
                    auto x = (IRPlayWAVInstruction*)in.get();
                    x->SetWavTime(options.soundLength(x->GetWavName()));
                } else if (in->GetType() == IRInstructionType::Transmission) {
                    auto x = (IRTransmissionInstructrion*)in.get();
                    x->SetWavTime(options.soundLength(x->GetWavName()));
                }
            }
            // Registers: LangUMS's unused unit types for players 1-8, without the pairs that the map uses and those
            // that the program itself reads or changes (its deaths conditions and set/add/remove deaths; units it
            // makes, kills, removes or gives), also in its direct triggers.
            MapUse taken = use;
            for (const auto& in : ir.GetInstructions()) {
                switch (in->GetType()) {
                    case IRInstructionType::DeathCond: {
                        auto x = (const IRDeathCondInstruction*)in.get();
                        useCounter(taken, x->GetPlayerId(), x->GetUnitId());
                        break;
                    }
                    case IRInstructionType::SetDeaths: {
                        auto x = (const IRSetDeathsInstruction*)in.get();
                        useCounter(taken, x->GetPlayerId(), x->GetUnitId());
                        break;
                    }
                    case IRInstructionType::IncDeaths: {
                        auto x = (const IRIncDeathsInstruction*)in.get();
                        useCounter(taken, x->GetPlayerId(), x->GetUnitId());
                        break;
                    }
                    case IRInstructionType::DecDeaths: {
                        auto x = (const IRDecDeathsInstruction*)in.get();
                        useCounter(taken, x->GetPlayerId(), x->GetUnitId());
                        break;
                    }
                    case IRInstructionType::Spawn: {
                        auto x = (const IRSpawnInstruction*)in.get();
                        useCounter(taken, x->GetPlayerId(), x->GetUnitId());
                        break;
                    }
                    case IRInstructionType::Kill: {
                        auto x = (const IRKillInstruction*)in.get();
                        useCounter(taken, x->GetPlayerId(), x->GetUnitId());
                        break;
                    }
                    case IRInstructionType::Remove: {
                        auto x = (const IRRemoveInstruction*)in.get();
                        useCounter(taken, x->GetPlayerId(), x->GetUnitId());
                        break;
                    }
                    case IRInstructionType::Give: {
                        auto x = (const IRGiveInstruction*)in.get();
                        useCounter(taken, x->GetSrcPlayerId(), x->GetUnitId());
                        useCounter(taken, x->GetDstPlayerId(), x->GetUnitId());
                        break;
                    }
                    default: break;
                }
            }
            for (const ClassicTrigger& t : decode(triggerBytes(direct))) {
                MapUse d = mapUse(Chk{}, {t});
                taken.counters.insert(d.counters.begin(), d.counters.end());
            }
            std::vector<uint8_t> units;
            for (CHK::UnitType u : CHK::UnusedUnitTypes) units.push_back(uint8_t(u));
            std::sort(units.begin(), units.end());
            std::vector<RegisterDef> pool;
            for (int p = 0; p < kPlayersWithCounters; ++p)
                for (uint8_t u : units)
                    if (!taken.counters.count({p, int(u)})) pool.push_back(RegisterDef{uint8_t(p), u});
            Compiler compiler(false);
            compiler.SetCustomRegisterDefinitions(pool);
            compiler.SetTriggersOwner(kTriggerOwner);
            compiler.Compile(ir.GetInstructions(), file, false);
        } catch (const IRCompilerException& e) {
            error.message = e.what();
            if (e.GetASTNode()) place(buffer, e.GetASTNode()->GetCharIndex(), error);
            return false;
        } catch (const CompilerException& e) {
            error.message = e.what();
            if (e.GetInstruction() && e.GetInstruction()->GetASTNode()) place(buffer, e.GetInstruction()->GetASTNode()->GetCharIndex(), error);
            return false;
        } catch (const std::exception& e) {
            error.message = e.what();
            return false;
        } catch (const char* e) {
            error.message = e;
            return false;
        }
        out.ir = ir.DumpInstructions(false);
        wavNames = ir.GetWavFilenames();
        const auto& b = trig.GetBytes();
        generated.resize(b.size() / sizeof(CHK::Trigger));
        if (!generated.empty()) std::memcpy(generated.data(), b.data(), generated.size() * sizeof(CHK::Trigger));
        out.runnerTriggers = int(generated.size());
    }
    // Timers with no runner: the hyper triggers of the runner (Always, Preserve trigger, Wait 0), so that the timers'
    // trigger cycle is 2 frames (the runner has them already).
    if (generated.empty() && source.find(std::string("\n") + kDynamicTimersHeader) != std::string::npos) {
        for (int q = 0; q < 5; ++q) {  // (as LangUMS's Compiler makes them: 5, each Preserve trigger and 63 x Wait 0)
            CHK::Trigger h{};
            h.m_ExecutionFlags = 0;
            h.m_ExecutionMask[kTriggerOwner - 1] = 1;
            h.m_Conditions[0].m_Condition = CHK::TriggerConditionType::Always;
            h.m_Conditions[0].m_Flags = 16;
            h.m_Actions[0].m_ActionType = CHK::TriggerActionType::PreserveTrigger;
            for (int i = 1; i < 64; ++i) {
                CHK::TriggerAction& a = h.m_Actions[size_t(i)];
                a.m_Group = 7, a.m_ActionType = CHK::TriggerActionType::Wait, a.m_Milliseconds = 0, a.m_Flags = 16;
            }
            generated.push_back(h);
        }
        directForOwner = true;
    }
    // The game leaves out a computer slot with no units (Editor::gameSlots): its triggers do not run.
    if (runner || directForOwner) {
        const Section* ownr = work.find("OWNR");
        const bool computer = ownr && ownr->data.size() >= size_t(kTriggerOwner) && ownr->data[size_t(kTriggerOwner - 1)] == kOwnrComputer;
        bool ownerUnits = false;
        for (const Unit& u : readUnits(work)) ownerUnits = ownerUnits || u.owner == kTriggerOwner - 1;
        if (!computer || !ownerUnits) {
            out.idleOwnerWarning = int(out.warnings.size());
            out.warnings.push_back(std::string("Player 8 runs ") + (runner ? "the program runner's triggers" : "triggers that no player owns") +
                                   ": make Player 8 a computer player with a unit on the map, or they do not run");
            out.idleOwner = kTriggerOwner - 1;
        }
    }

    wavNames.insert(directWavs.begin(), directWavs.end());
    // Switches: LangUMS's numbers to the switches that the map does not use or name (nor the program's direct triggers).
    std::vector<int> freeSwitches;
    for (int s = 0; s < 256; ++s)
        if (!use.switches[size_t(s)] && !userSwitches.count(s)) freeSwitches.push_back(s);
    std::set<uint8_t> runnerSwitches;
    forEachSwitch(generated, [&](uint8_t& s) { runnerSwitches.insert(s); });
    const size_t linkSwitches = size_t(std::count_if(links.begin(), links.end(), [](const auto& l) { return l.second != size_t(-1); }));
    if (runnerSwitches.size() + linkSwitches > freeSwitches.size()) {
        error.message = "the program needs " + std::to_string(runnerSwitches.size() + linkSwitches) + " switches and the map has " +
                        std::to_string(freeSwitches.size()) + " that its triggers do not use";
        return false;
    }
    std::map<uint8_t, uint8_t> remap;
    size_t nextFree = 0;
    for (uint8_t s : runnerSwitches) remap[s] = uint8_t(freeSwitches[nextFree++]);
    forEachSwitch(generated, [&](uint8_t& s) { s = remap[s]; });
    // The links of split direct handlers: the part before sets the switch, the part after tests and clears it.
    int link = -1;
    for (const auto& l : links) {
        CHK::Trigger& t = direct[l.first];
        if (l.second == size_t(-1)) {
            t.m_Conditions[0].m_Arg0 = uint8_t(link);
            for (auto& a : t.m_Actions)  // its Clear (after Preserve, or first)
                if (a.m_ActionType == CHK::TriggerActionType::SetSwitch && a.m_Modifier == uint8_t(CHK::TriggerActionState::ClearSwitch)) {
                    a.m_Arg0 = uint32_t(link);
                    break;
                }
        } else {
            link = freeSwitches[nextFree++];
            t.m_Actions[l.second].m_Arg0 = uint32_t(link);
        }
    }

    // The block: direct triggers, then the runner's.
    std::vector<CHK::Trigger> block = direct;
    block.insert(block.end(), generated.begin(), generated.end());
    const Bytes bytes = triggerBytes(block);
    std::vector<ClassicTrigger> decoded = decode(bytes);

    DynamicTriggerOutput& o = out.output;
    o.first = uint32_t(classic.triggers.size());
    o.count = uint32_t(decoded.size());
    o.crc = crc32(bytes.data(), bytes.size());
    o.strings = strings.added;
    std::sort(o.strings.begin(), o.strings.end());
    for (int s = 0; s < 64; ++s)
        if (upus.m_Used[size_t(s)] && !usedBefore[size_t(s)]) o.cuwpSlots.push_back(s);
    std::set<int> sw;
    std::set<std::pair<int, int>> deaths;
    for (const ClassicTrigger& t : decoded) {
        for (int i = 0; i < t.conditionCount(); ++i) {
            const ClassicCondition& c = t.conditions[size_t(i)];
            if (c.type == 11) sw.insert(c.resource);
            if (c.type == 15 && c.player < 8) deaths.insert({int(c.player), int(c.unit)});
        }
        for (int i = 0; i < t.actionCount(); ++i) {
            const ClassicAction& a = t.actions[size_t(i)];
            if (a.type == 13) sw.insert(int(a.number));
            if (a.type == 45 && a.player < 8) deaths.insert({int(a.player), int(a.unit)});
        }
    }
    o.switches.assign(sw.begin(), sw.end());
    o.deathCounters.assign(deaths.begin(), deaths.end());

    // Sound files: an entry in WAV for each (the file itself must be in the map's archive).
    if (!wavNames.empty()) {
        Section* wav = work.find("WAV ");
        Bytes w = wav ? wav->data : Bytes(512 * 4, 0);
        w.resize(std::max(w.size(), size_t(512 * 4)));
        for (const std::string& name : wavNames) {
            const uint32_t id = uint32_t(strings.FindSound("staredit\\wav\\" + name) + 1);
            bool there = false;
            int freeSlot = -1;
            for (int s = 0; s < 512; ++s) {
                uint32_t v;
                std::memcpy(&v, w.data() + s * 4, 4);
                if (v == id) there = true;
                if (!v && freeSlot < 0) freeSlot = s;
            }
            if (there || id == 0) continue;
            if (freeSlot < 0) {
                error.message = "the map has no free sound entry (WAV) for " + name;
                return false;
            }
            std::memcpy(w.data() + freeSlot * 4, &id, 4);
            o.wavSlots.push_back(freeSlot);
            out.warnings.push_back("the sound file staredit\\wav\\" + name + " must be in the map's archive");
        }
        work.set("WAV ", w);
    }

    // Write.
    classic.triggers.insert(classic.triggers.end(), decoded.begin(), decoded.end());
    writeClassicTriggers(work, classic);
    stringTable.write(work);
    if (!o.cuwpSlots.empty()) {
        Bytes up(sizeof(uprp.m_Slots)), us(upus.m_Used.begin(), upus.m_Used.end());
        std::memcpy(up.data(), uprp.m_Slots.data(), up.size());
        work.set("UPRP", up);
        work.set("UPUS", us);
    }
    chk = std::move(work);
    return true;
}

bool compileDynamicTriggers(Chk& chk, const std::string& source, const DynamicTriggerOutput* previous,
                            const DynamicTriggerOptions& options, DynamicTriggerResult& out, DynamicTriggerError& error) {
    out = {};
    error = {};
    // The map changes only at the end of a compile that worked; an error in LangUMS's code gives its message.
    try {
        return compileImpl(chk, source, previous, options, out, error);
    } catch (const std::exception& e) {
        error.message = e.what();
    } catch (const char* e) {
        error.message = e;
    } catch (...) {
        error.message = "the compiler stopped with an unknown error";
    }
    out = {};
    return false;
}

}  // namespace stardraft
