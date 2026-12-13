#include "stardraft/import_codegen.h"

// EUD Editor 3's classic triggers to epScript: the text of ClassicTriggerEditor.GetFileText (ClassicTriggerEditor.vb,
// Trigger.vb, TriggerCodeBlock.vb and ArgValue.vb in EUD Editor 3's Class/TriggerEditor/ClassicEditor), before its Lua
// macro step (MacroApply). That step also puts "import PluginVariables as msqcvar;" before the text; the importer adds
// that line itself when the code uses msqcvar. The "<? ... ?>" parts stay as EUD Editor 3 writes them (the macro step
// expands them), with one exception: "<? LuaPlayerVariable = N?>" in each player's part. It only sets a Lua variable for
// the macros, and the macro step writes nothing for it, so when the file has no other macro it goes (its indent stays).
//
// The lines end in CRLF, as EUD Editor 3's StringBuilder.AppendLine writes them. Where EUD Editor 3 writes code that
// does not build, or stops with an error, the text here gets an epScript comment and `problems` gets a line.

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string_view>

namespace stardraft {

namespace {

#include "data/ee3_classic_functions.inc"

constexpr const char* kNl = "\r\n";

// TriggerFunction.EFType
enum FType { Action = 0, Condition = 1, Plib = 2, Lua = 3, UserFunc = 4, ExternFunc = 5, Args = 6, None = 7 };

const char* typeName(int64_t t) {
    static const char* const kNames[] = {"Action", "Condition", "Plib", "Lua", "UserFunc", "ExternFunc", "Args", "None"};
    return t >= 0 && t < 8 ? kNames[t] : "unknown";
}

template <size_t N>
bool listed(const char* const (&names)[N], const std::string& name) {
    for (const char* n : names)
        if (name == n) return true;
    return false;
}

std::string spaces(int intend) { return std::string(size_t(intend) * 4, ' '); }

// ArgValue.LuaCover: the text in double quotes (once: a text in quotes keeps its quotes).
std::string luaCover(std::string s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return "\"" + s + "\"";
}

std::string replaceAll(std::string s, std::string_view from, std::string_view to) {
    for (size_t i = s.find(from); i != std::string::npos; i = s.find(from, i + to.size())) s.replace(i, from.size(), to);
    return s;
}

struct Gen {
    const nrbf::Graph& g;
    const ImportCodeContext& ctx;
    std::vector<std::string>& problems;
    std::set<std::string> said;  // (a problem once)
    bool hasImports = false;
    // The budget of the whole file: blocks can be shared (one object, used by many arguments, or by itself), and each use
    // writes the block again, so a small file can ask for text without end. Past the budget the file is not made.
    static constexpr size_t kMaxBlocks = 200000;          // blocks written
    static constexpr size_t kMaxText = 16 * 1024 * 1024;  // bytes of code
    size_t blocks = 0;
    bool over = false;
    bool spend(size_t textSize) {
        if (!over && (blocks > kMaxBlocks || textSize > kMaxText)) {
            over = true;
            problems.push_back("the classic triggers make more code than an import allows (shared blocks?): not made");
        }
        return !over;
    }
    std::string where;  // the trigger that the problems are about ("trigger 3")
    // Marks around each trigger's parts (ee3ClassicTriggerCodeMarked): "/*@sd:c*/" a condition, "/*@sd:a*/" an action,
    // "/*@sd:x*/" the trigger's code text, "/*@sd:w*/" a whole trigger that waits, each up to "/*@sd:e*/"; "/*@sd:t N*/"
    // where trigger N (0-based) starts, "/*@sd:p N*/" where player N's part starts. The macro step leaves them as they are.
    bool marks = false;
    std::string mark(const char* kind, const std::string& code) const { return marks ? std::string("/*@sd:") + kind + "*/" + code + "/*@sd:e*/" : code; }

    // A problem of the trigger in `where`: "trigger 3: <p>"; `verb`: "trigger 3 <p>" ("uses the macro ...").
    void problem(const std::string& p, bool verb = false) {
        const std::string line = where.empty() ? p : where + (verb ? " " : ": ") + p;
        if (said.insert(line).second) problems.push_back(line);
    }

    // A string member: `null` true when it is Nothing (EUD Editor 3 then fails where it uses the text's length).
    std::string str(const nrbf::Object* o, std::string_view member, bool* null = nullptr) const {
        const nrbf::Value& v = g.value(o, member);
        if (null) *null = v.kind != nrbf::Value::Kind::String;
        return v.kind == nrbf::Value::Kind::String ? v.s : std::string();
    }

    // TriggerCodeBlock.GetCodeFunction: is the function in EUD Editor 3's lists (TriggerManager.GetTriggerList)?
    bool known(int64_t type, const std::string& name) const {
        switch (type) {
        case Action: return listed(kEe3ClassicActions, name);
        case Condition: return listed(kEe3ClassicConditions, name);
        case Plib: return listed(kEe3ClassicPlib, name);
        case Lua: return listed(kEe3ClassicLua, name);
        // The functions of the imported files: EUD Editor 3 reads them from the files' code. That code is not here, so a
        // function of an import counts as there when the file has imports.
        case ExternFunc: return hasImports;
        default: return false;
        }
    }

    // ArgValue.GetCodeText.
    std::string argCode(const nrbf::Object* a, bool luaCover, int depth) {
        if (!a) {
            problem("an argument is missing");
            return "/* EUD Editor 3: no value */";
        }
        const std::string type = str(a, "ValueType");
        bool null = false;
        std::string v;
        if (type == "Variable") {
            v = str(a, "ValueString") + str(a, "ValueString2");
            if (luaCover) v = ::stardraft::luaCover(v);
        } else if (type == "Function") {
            const nrbf::Object* block = g.get(a, "CodeBlock");
            if (!block) {
                problem("an argument has no function selected (EUD Editor 3 writes FuncNoSelect)");
                v = "FuncNoSelect";
            } else {
                bool unknown = false;
                v = blockCode(block, 0, luaCover, depth + 1, unknown);
                if (unknown) v = "/* EUD Editor 3: no function " + str(block, "FName") + " */";
                else if (luaCover && g.number(block, "FType") != Lua) v = ::stardraft::luaCover(v);
            }
        } else if (g.value(a, "IsArgNumber").asBool()) {
            const int64_t n = g.number(a, "ValueNumber");
            if (type == "TrgLocation") {
                v = std::to_string(n + 1);
                // The location by its index in the map (the old editor wrote the number; the name is the label it showed).
                if (!ctx.locationNames.empty() && (n < 0 || size_t(n) >= ctx.locationNames.size() || ctx.locationNames[size_t(n)].empty()))
                    problem("location " + std::to_string(n + 1) + " (" + str(a, "ValueString") + ") is not in the map");
            } else {
                v = std::to_string(n);
            }
        } else {
            v = str(a, "ValueString", &null);
            if (type == "TrgProperty") v = "UnitProperty(" + v + ")", null = false;
            static const std::set<std::string> kQuoted = {"TrgString", "FormatString", "WAVName", "TrgSwitch", "TrgAIScript"};
            static const std::set<std::string> kBare = {"TrgAllyStatus", "TrgComparison", "TrgModifier", "TrgOrder", "TrgPlayer", "TrgPropState",
                                                        "TrgResource", "TrgScore", "TrgSwitchAction", "TrgSwitchState", "BGM"};
            if (null) {
                // (EUD Editor 3: an argument that was never set has no text: it writes nothing, or stops at its length)
                problem("an argument of type " + (type.empty() ? std::string("RawCode") : type) + " has no value");
                return "/* EUD Editor 3: no value */";
            }
            if (type == "TrgSwitch" && !ctx.switchNames.empty()) {
                // The switch by its name in the map (or "Switch N"), as the old editor listed them.
                bool found = false;
                for (size_t k = 0; k < ctx.switchNames.size() && !found; ++k)
                    found = v == ctx.switchNames[k] || v == "Switch " + std::to_string(k + 1);
                if (!found) problem("the switch \"" + v + "\" is not in the map");
            }
            if (kQuoted.count(type)) v = ::stardraft::luaCover(v);
            else if (luaCover && !kBare.count(type)) v = ::stardraft::luaCover(v);
        }
        if (luaCover) {
            v = replaceAll(v, "\\\"", "\x01");
            v = replaceAll(v, "\\", "\\\\");
            v = replaceAll(v, "\x01", "\\\"");
        }
        return v;
    }

    // TriggerCodeBlock.GetCodeText. `unknown`: the function is not in EUD Editor 3's lists (it then writes "").
    std::string blockCode(const nrbf::Object* b, int intend, bool isLua, int depth, bool& unknown) {
        unknown = false;
        if (!spend(0) || (++blocks, !spend(0))) return unknown = true, std::string();
        const int64_t type = g.number(b, "FType");
        const std::string name = str(b, "FName");
        if (depth > 64) {
            problem("the functions in " + name + " are nested too deep");
            unknown = true;
            return "";
        }
        if (type == UserFunc || type == Args || type == None || type < 0 || type > None) {
            // (EUD Editor 3 has no list for these types: its GetFileText stops with an error)
            problem(name + " is a block of type " + typeName(type) + ": EUD Editor 3 cannot build it");
            unknown = true;
            return "";
        }
        if (!known(type, name)) {
            problem(name + " is not a function of EUD Editor 3 (" + typeName(type) + "): EUD Editor 3 writes no code for it");
            unknown = true;
            return "";
        }
        if (type == Lua) problem("uses the macro " + name + ": needs EUD Editor 3's build", true);
        const std::vector<nrbf::Value> args = g.items(g.get(b, "Args"));
        auto arg = [&](size_t k, bool lua) {
            if (k >= args.size()) {
                problem(name + " has " + std::to_string(args.size()) + " arguments, fewer than it needs");
                return std::string("/* EUD Editor 3: no value */");
            }
            return argCode(g.get(args[k]), lua, depth);
        };

        bool firstCode = false;
        std::string r;
        if (!isLua) {
            if (type == Lua) r = "<?", firstCode = true, isLua = true;
        } else if (type != Lua) {
            isLua = false;
        }
        bool system = false;
        if ((type == Action || type == Condition) && name == "RawCode") system = true, r += arg(0, isLua);
        if (type == Condition && name == "Var") {
            system = true;
            r += arg(0, isLua);
            const std::string op = arg(1, isLua);
            r += op == "Exactly" ? " == " : op == "AtLeast" ? " >= " : op == "AtMost" ? " <= " : op;
            r += arg(2, isLua);
        }
        if (type == Action && name == "SetVar") {
            system = true;
            r += arg(0, isLua);
            const std::string op = arg(1, isLua);
            r += op == "SetTo" ? " = " : op == "Add" ? " += " : op == "Subtract" ? " -= " : op;
            r += arg(2, isLua);
        }
        if (!system) {
            r += type == ExternFunc ? str(b, "FGroup") + "." + name + "(" : name + "(";
            for (size_t k = 0; k < args.size(); ++k) {
                if (k) r += ", ";
                r += argCode(g.get(args[k]), isLua, depth);
            }
            r += ")";
        }
        if (firstCode) r += "?>";
        if (!spend(r.size())) return unknown = true, std::string();
        return spaces(intend) + r;
    }

    // An action's line: the block's code and ";" (EUD Editor 3: ";" alone when it does not know the function).
    std::string actionLine(const nrbf::Object* b, int intend) {
        if (!b) {
            problem("an action is missing");
            return spaces(intend) + "/* EUD Editor 3: no action */;";
        }
        bool unknown = false;
        const std::string code = blockCode(b, intend, false, 0, unknown);
        const std::string text = unknown ? "/* EUD Editor 3: no code for " + str(b, "FName") + " */" : code.substr(std::min(code.size(), spaces(intend).size()));
        return spaces(intend) + mark("a", text + ";");
    }

    // A condition's code ("" when EUD Editor 3 does not know the function: it then leaves the condition out).
    std::string conditionCode(const nrbf::Object* b, int intend) {
        if (!b) return problem("a condition is missing"), std::string();
        bool unknown = false;
        std::string code = blockCode(b, intend, false, 0, unknown);
        if (unknown) return std::string();
        return spaces(intend) + mark("c", code.substr(std::min(code.size(), spaces(intend).size())));
    }

    // Trigger.GetTriggerCodeText.
    std::string triggerCode(const nrbf::Object* t, int intend) {
        std::string sb;
        auto line = [&](const std::string& s) { sb += s, sb += kNl; };
        const std::string flag = "PreserveFlag";
        const std::string ispace = spaces(intend);
        std::vector<const nrbf::Object*> conditions, actions;
        for (const nrbf::Value& v : g.items(g.get(t, "Condition"))) conditions.push_back(g.get(v));
        for (const nrbf::Value& v : g.items(g.get(t, "Actions"))) actions.push_back(g.get(v));
        const bool onlyCode = g.value(t, "IsOnlyCode").asBool();
        const bool preserved = g.value(t, "IsPreserved").isNull() ? true : g.value(t, "IsPreserved").asBool();
        bool waitable = false;
        for (const nrbf::Object* a : actions)
            if (a && g.number(a, "FType") == Lua && str(a, "FName") == "Wait") waitable = true;

        int tstart = 0;
        const size_t start = sb.size();
        const bool marked = marks;
        if (waitable) marks = false;  // (a trigger that waits is one epScript block: no marks in it)
        if (!onlyCode) line(ispace + "{");
        line(waitable && !onlyCode ? str(t, "CodeText") : mark("x", str(t, "CodeText")));
        if (!onlyCode) {
            if (waitable) {
                if (!preserved) line(ispace + "    const " + flag + " = EUDLightBool();");
                line(ispace + "    <? WaitStart()?>");
                if (!preserved) line(ispace + "    if (" + flag + ".IsCleared()){");
                line(ispace + "    <? WaitConditionStart()?>");
                std::string con;
                for (const nrbf::Object* c : conditions) {
                    std::string r = conditionCode(c, intend + 2);
                    if (tstart != 0) r = std::string(" && ") + kNl + r;
                    if (!r.empty()) con += r, ++tstart;
                }
                if (con.empty()) con = ispace + "        Always()";
                line(con);
                line(ispace + "    <? WaitConditionEnd()?>");
                line(ispace + "    <? WaitActionStart()?>");
                for (const nrbf::Object* a : actions) line(actionLine(a, intend + 2));
                if (!preserved) line(ispace + "        DoActions(" + flag + ".Set());");
                line(ispace + "    <? WaitActionEnd()?>");
                line(ispace + "    <? WaitEnd()?>");
                if (!preserved) line(ispace + "    }");
                if (marked) {  // (the whole trigger: an epScript block)
                    marks = true;
                    line(ispace + "}");
                    return sb.substr(0, start) + "/*@sd:w*/" + sb.substr(start) + "/*@sd:e*/";
                }
            } else {
                if (!preserved) line(ispace + "    const " + flag + " = EUDLightBool();");
                const bool test = !(conditions.empty() && preserved);
                if (test) {
                    line(ispace + "    if (");
                    if (!preserved) sb += ispace + "        " + flag + ".IsCleared()", ++tstart;
                    for (const nrbf::Object* c : conditions) {
                        std::string r = conditionCode(c, intend + 2);
                        if (tstart != 0) r = std::string(" && ") + kNl + r;
                        if (!r.empty()) sb += r, ++tstart;
                    }
                    line("");
                    line(ispace + "    ){");
                }
                for (const nrbf::Object* a : actions) line(actionLine(a, intend + 2));
                if (!preserved) line(ispace + "        DoActions(" + flag + ".Set());");
                if (test) line(ispace + "    }");
            }
        }
        if (!onlyCode) line(ispace + "}");
        return sb;
    }
};

}  // namespace

namespace {

bool classicCode(const nrbf::Graph& g, const nrbf::Object* scripter, const ImportCodeContext& ctx, bool marks, std::vector<Ee3ClassicTrigger>* info,
                 std::string& eps, std::vector<std::string>& problems) {
    eps.clear();
    if (!scripter || scripter->shortName() != "ClassicTriggerEditor") {
        problems.push_back("classic triggers: the file has no classic trigger editor");
        return false;
    }
    Gen gen{g, ctx, problems};
    gen.marks = marks;

    // IsMain: the project's main file (TEData.MainFile) is this file.
    bool isMain = false;
    if (const nrbf::Object* main = g.get(g.get(g.root(), "TEData"), "MainFile"))
        if (const nrbf::Object* s = g.get(main, "Scripter")) isMain = s->id == scripter->id;

    // LoadInit: the triggers are in TriggerListCollection; in older files in TriggerList.
    const nrbf::Object* list = g.get(scripter, "TriggerListCollection");
    if (!list) list = g.get(scripter, "TriggerList");
    std::vector<const nrbf::Object*> triggers;
    for (const nrbf::Value& v : g.items(list))
        if (const nrbf::Object* t = g.get(v)) triggers.push_back(t);

    std::string sb;
    auto line = [&](const std::string& s) { sb += s, sb += kNl; };

    // GetEpsText: the imports, the global variables, then ClassicTriggerExec with each player's triggers.
    line("/*================Start Import================*/");
    for (const nrbf::Value& v : g.items(g.get(scripter, "ImportFiles"))) {
        const nrbf::Object* imp = g.get(v);
        if (!imp) continue;
        gen.hasImports = true;
        line("import " + gen.str(imp, "vfolder") + " as " + gen.str(imp, "vname") + ";");
    }
    line("/*================End Import================*/");

    line("/*================Start Var================*/");
    for (const nrbf::Value& v : g.items(g.get(scripter, "globalVar"))) {
        const nrbf::Object* var = g.get(v);
        if (!var) continue;
        const std::string name = gen.str(var, "vname"), type = gen.str(var, "vtype"), init = gen.str(var, "vinit");
        const bool none = init == "NULL", many = init.find(',') != std::string::npos;
        if (type == "Default") line(none ? "var " + name + ";" : "var " + name + " = " + init + ";");
        else if (type == "Const") line("const " + name + " = " + (none ? "0" : init) + ";");
        else if (type == "PVariable") line("const " + name + " = " + (none ? "PVariable()" : "PVariable(list(" + init + "))") + ";");
        else if (type == "Array") line("const " + name + " = " + (none ? "EUDArray(10)" : many ? "[" + init + "]" : "EUDArray(" + init + ")") + ";");
        else if (type == "VArray") line("const " + name + " = " + (none ? "EUDVArray(10)()" : many ? "VArray(" + init + ")" : "EUDVArray(" + init + ")()") + ";");
        else problems.push_back("the global variable " + name + " has the type \"" + type + "\": EUD Editor 3 writes no code for it");
    }
    line("/*================End Var================*/");

    // The players that each trigger runs for.
    std::vector<std::vector<size_t>> playerTriggers(8);
    for (size_t i = 0; i < triggers.size(); ++i) {
        const nrbf::Object* t = triggers[i];
        const std::string comment = gen.str(t, "CommentString");
        const std::string label = "trigger " + std::to_string(i + 1) + (comment.empty() ? "" : " (\"" + comment + "\")");
        std::vector<nrbf::Value> players = g.items(g.get(t, "PlayerEnabled"));
        std::vector<nrbf::Value> forces = g.items(g.get(t, "ForceEnabled"));
        players.resize(8), forces.resize(7);
        bool run[8] = {};
        for (int p = 0; p < 8; ++p) run[p] = players[size_t(p)].asBool();
        if (forces[0].asBool())  // All players
            for (bool& r : run) r = true;
        // Force 1 to 4, the human players and the computers: EUD Editor 3 takes them from the map's players (FORC and
        // OWNR) at build time. Its force test compares each player's force with the trigger's position less 1, not with
        // the checked force: this does the same, so that the code is the same.
        const bool haveForces = ctx.playerForces.size() >= 8, haveControls = ctx.playerControls.size() >= 8;
        for (int f = 1; f <= 4; ++f) {
            if (!forces[size_t(f)].asBool()) continue;
            if (!haveForces) {
                problems.push_back(label + " runs for Force " + std::to_string(f) +
                                   ": the map's forces are not known here, so it runs only for the players that it names");
                continue;
            }
            const int forceNum = int(i) - 1;
            bool same = true;
            for (int p = 0; p < 8; ++p) {
                const int force = ctx.playerForces[size_t(p)];
                if (force == forceNum) run[p] = true;
                if ((force == forceNum) != (force == f - 1)) same = false;
            }
            if (!same)
                problems.push_back(label + " runs for Force " + std::to_string(f) + ": EUD Editor 3 gives it to the players of " +
                                   (forceNum >= 0 && forceNum <= 3 ? "Force " + std::to_string(forceNum + 1) : std::string("no force")) +
                                   " (it compares the force with the trigger's position), and so does the import");
        }
        // (MapData.vb: an owner of 3, 5 or 7 is a computer, 6 is a human)
        auto control = [&](int p) { return ctx.playerControls[size_t(p)]; };
        if (forces[5].asBool()) {
            if (!haveControls)
                problems.push_back(label + " runs for the human players: the map's player types are not known here, so it runs only for the players that it names");
            else
                for (int p = 0; p < 8; ++p)
                    if (control(p) == 6) run[p] = true;
        }
        if (forces[6].asBool()) {
            if (!haveControls)
                problems.push_back(label + " runs for the computer players: the map's player types are not known here, so it runs only for the players that it names");
            else
                for (int p = 0; p < 8; ++p)
                    if (control(p) == 3 || control(p) == 5 || control(p) == 7) run[p] = true;
        }
        for (int p = 0; p < 8; ++p)
            if (run[p]) playerTriggers[size_t(p)].push_back(i);
        if (info) {
            Ee3ClassicTrigger it;
            it.name = comment;
            const nrbf::Value& enabled = g.value(t, "IsEnabled");
            it.enabled = enabled.isNull() || enabled.asBool();
            it.preserved = g.value(t, "IsPreserved").isNull() ? true : g.value(t, "IsPreserved").asBool();
            it.onlyCode = g.value(t, "IsOnlyCode").asBool();
            for (const nrbf::Value& v : g.items(g.get(t, "Actions")))
                if (const nrbf::Object* a = g.get(v); a && g.number(a, "FType") == Lua && gen.str(a, "FName") == "Wait") it.waitable = true;
            for (int p = 0; p < 8; ++p)
                if (run[p]) it.players.push_back(p);
            info->push_back(it);
        }
    }
    if (info) {
        bool isMainFile = false;
        if (const nrbf::Object* main = g.get(g.get(g.root(), "TEData"), "MainFile"))
            if (const nrbf::Object* s = g.get(main, "Scripter")) isMainFile = s->id == scripter->id;
        if (!isMainFile) return problems.push_back("classic triggers: not the main file, so its triggers stay in its code"), false;
    }

    // The code of each trigger (the same for each player that it runs for: made once).
    std::vector<std::string> code(triggers.size());
    std::vector<bool> made(triggers.size(), false);
    line("function ClassicTriggerExec(){");
    if (!isMain) line("    const _origcp = getcurpl();");
    for (int player = 0; player < 8; ++player) {
        const std::vector<size_t>& tlist = playerTriggers[size_t(player)];
        if (tlist.empty()) continue;
        const std::string p = std::to_string(player);
        line("    /*================Start Player " + std::to_string(player + 1) + "================*/");
        line("    if (playerexist(" + p + "))");
        line("    {");
        line("        setcurpl(" + p + ");");
        line("        const cp = " + p + ";");
        line("        <? LuaPlayerVariable = " + p + "?>");
        if (marks) line("/*@sd:p " + p + "*/");
        for (size_t i : tlist) {
            const nrbf::Object* t = triggers[i];
            const nrbf::Value& enabled = g.value(t, "IsEnabled");
            if (!enabled.isNull() && !enabled.asBool()) continue;  // (a disabled trigger: no code)
            if (!made[i]) {
                const std::string comment = gen.str(t, "CommentString");
                gen.where = "trigger " + std::to_string(i + 1) + (comment.empty() ? "" : " (\"" + comment + "\")");
                code[i] = gen.triggerCode(t, 2);
                gen.where.clear();
                made[i] = true;
            }
            if (marks) line("/*@sd:t " + std::to_string(i) + "*/");
            sb += code[i];
            if (!gen.spend(sb.size())) break;
        }
        line("    }");
        line("    /*================End Player " + std::to_string(player + 1) + "================*/");
    }
    if (!isMain) line("    setcurpl(_origcp);");
    line("}");

    // GetFileText: the main file also calls the triggers before the others (beforeTriggerExec).
    if (isMain) sb += std::string("function beforeTriggerExec(){") + kNl + "\tClassicTriggerExec();" + kNl + "}";

    // "<? LuaPlayerVariable = N?>": the macro step writes "" for it. When no other macro is left ("<?", or "@Name(" with
    // a macro's name, which the macro step makes into "<? ?>"), it goes here too, so the file needs no macro step.
    std::string rest = sb;
    for (int p = 0; p < 8; ++p) rest = replaceAll(rest, "<? LuaPlayerVariable = " + std::to_string(p) + "?>", "");
    bool macros = rest.find("<?") != std::string::npos;
    for (size_t at = rest.find('@'); at != std::string::npos && !macros; at = rest.find('@', at + 1)) {
        size_t e = at + 1;
        while (e < rest.size() && (std::isalnum(static_cast<unsigned char>(rest[e])) || rest[e] == '_')) ++e;
        macros = e < rest.size() && rest[e] == '(' && listed(kEe3ClassicLua, rest.substr(at + 1, e - at - 1));
    }
    if (!macros) sb = std::move(rest);
    if (!gen.spend(sb.size())) return eps.clear(), false;
    eps = std::move(sb);
    return true;
}

}  // namespace

bool ee3ClassicTriggerCode(const nrbf::Graph& g, const nrbf::Object* scripter, const std::string& fileName, const ImportCodeContext& ctx,
                           std::string& eps, std::vector<std::string>& problems) {
    (void)fileName;  // (EUD Editor 3 uses it only in the macro step's error texts)
    return classicCode(g, scripter, ctx, false, nullptr, eps, problems);
}

bool ee3ClassicTriggerCodeMarked(const nrbf::Graph& g, const nrbf::Object* scripter, const ImportCodeContext& ctx, std::string& eps,
                                 std::vector<Ee3ClassicTrigger>& triggers, std::vector<std::string>& problems) {
    triggers.clear();
    std::vector<std::string> ignored;  // (the same problems as the code without marks: reported from that one)
    if (!classicCode(g, scripter, ctx, true, &triggers, eps, ignored)) {
        for (const std::string& p : ignored)
            if (p.rfind("classic triggers: not the main file", 0) == 0) problems.push_back(p);
        return false;
    }
    return true;
}

std::string ee3ClassicStripMarks(const std::string& eps) {
    std::string out;
    out.reserve(eps.size());
    for (size_t i = 0; i < eps.size();) {
        const size_t at = eps.find("/*@sd:", i);
        if (at == std::string::npos) {
            out.append(eps, i, std::string::npos);
            break;
        }
        out.append(eps, i, at - i);
        const size_t close = eps.find("*/", at + 6);
        if (close == std::string::npos) {
            out.append(eps, at, std::string::npos);
            break;
        }
        i = close + 2;
        const char kind = eps[at + 6];
        if ((kind == 'p' || kind == 't') && eps.compare(i, 2, "\r\n") == 0) i += 2;  // (a mark on a line of its own: the line goes)
    }
    return out;
}

// --- The marked code to StarDraft triggers ---------------------------------------------------------------------------

namespace {

// Each name in epScript code (outside strings and comments), with what comes after it.
template <class F>
void eachName(const std::string& t, F&& f) {
    for (size_t i = 0; i < t.size();) {
        const char c = t[i];
        if (c == '"' || c == '\'') {
            size_t e = i + 1;
            while (e < t.size() && t[e] != c) e += t[e] == '\\' ? 2 : 1;
            i = e + 1;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '/') {
            i = t.find('\n', i);
            if (i == std::string::npos) return;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '*') {
            i = t.find("*/", i + 2);
            if (i == std::string::npos) return;
            i += 2;
        } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t e = i;
            while (e < t.size() && (std::isalnum(static_cast<unsigned char>(t[e])) || t[e] == '_')) ++e;
            if (i == 0 || t[i - 1] != '.') f(t.substr(i, e - i));
            i = e;
        } else {
            ++i;
        }
    }
}

bool usesName(const std::string& t, const std::string& name) {
    bool used = false;
    eachName(t, [&](const std::string& n) { used = used || n == name; });
    return used;
}

// Code that keeps something from one run to the next (a once, a variable, a flag): in EUD Editor 3 each player's copy of
// the trigger has its own, so such a trigger is not shared by its players.
bool keepsState(const std::string& t) {
    bool state = false;
    eachName(t, [&](const std::string& n) {
        state = state || n == "once" || n == "var" || n == "static" || n == "PVariable" || n == "StringBuffer" || n == "Db" ||
                (n.rfind("EUD", 0) == 0 && (n.find("Variable") != std::string::npos || n.find("Array") != std::string::npos ||
                                            n.find("Bool") != std::string::npos || n.find("Buffer") != std::string::npos || n.find("Queue") != std::string::npos ||
                                            n.find("Deque") != std::string::npos || n.find("Stack") != std::string::npos || n.find("Struct") != std::string::npos));
    });
    return state;
}

// The position after the "}" that closes the "{" at `open` (npos: none), past strings and comments.
size_t closeOf(const std::string& t, size_t open) {
    int depth = 0;
    for (size_t i = open; i < t.size(); ++i) {
        const char c = t[i];
        if (c == '"' || c == '\'') {
            size_t e = i + 1;
            while (e < t.size() && t[e] != c) e += t[e] == '\\' ? 2 : 1;
            i = e;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '/') {
            i = t.find('\n', i);
            if (i == std::string::npos) return i;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '*') {
            i = t.find("*/", i + 2);
            if (i == std::string::npos) return i;
            ++i;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}' && --depth == 0) {
            return i + 1;
        }
    }
    return std::string::npos;
}

std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

// A name for code: letters, digits and _ ("main" -> "main").
std::string identOf(const std::string& s) {
    std::string out;
    for (unsigned char c : s) out += std::isalnum(c) ? char(c) : '_';
    if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0]))) out = "f_" + out;
    return out;
}

// One player's copy of a trigger, from the marks.
struct Copy {
    std::vector<std::string> conditions;
    std::vector<std::string> actions;
    std::string text;   // the trigger's code text (before its conditions)
    std::string whole;  // a trigger that waits: all of it
    bool operator==(const Copy& o) const { return conditions == o.conditions && actions == o.actions && text == o.text && whole == o.whole; }
    std::string all() const {
        std::string s = text + whole;
        for (const auto& c : conditions) s += "\n" + c;
        for (const auto& a : actions) s += "\n" + a;
        return s;
    }
};

}  // namespace

size_t importCloseOf(const std::string& t, size_t open) { return closeOf(t, open); }
std::string importIdent(const std::string& s) { return identOf(s); }
std::string importUniqueIdent(const std::string& s, std::set<std::string>& taken) {
    const std::string base = identOf(s);
    std::string u = base;
    for (int k = 2; taken.count(u); ++k) u = base + "_" + std::to_string(k);
    taken.insert(u);
    return u;
}

namespace {
// Each name in code outside strings and comments, not after a ".": its place and length.
template <class F>
void eachNameAt(const std::string& t, F&& f) {
    for (size_t i = 0; i < t.size();) {
        const char c = t[i];
        if (c == '"' || c == '\'') {
            size_t e = i + 1;
            while (e < t.size() && t[e] != c) e += t[e] == '\\' ? 2 : 1;
            i = e + 1;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '/') {
            i = t.find('\n', i);
            if (i == std::string::npos) return;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '*') {
            i = t.find("*/", i + 2);
            if (i == std::string::npos) return;
            i += 2;
        } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t e = i;
            while (e < t.size() && (std::isalnum(static_cast<unsigned char>(t[e])) || t[e] == '_')) ++e;
            size_t b = i;
            while (b > 0 && (t[b - 1] == ' ' || t[b - 1] == '\t')) --b;
            if (b == 0 || t[b - 1] != '.') f(i, e - i);
            i = e;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            while (i < t.size() && (std::isalnum(static_cast<unsigned char>(t[i])) || t[i] == '_')) ++i;
        } else {
            ++i;
        }
    }
}

bool plainInt(const std::string& s) {
    std::string t = trimmed(s);
    if (!t.empty() && t[0] == '-') t = t.substr(1);
    if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X'))
        return std::all_of(t.begin() + 2, t.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
    return !t.empty() && t.size() < 11 && std::all_of(t.begin(), t.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
}
bool plainName(const std::string& s) {
    return !s.empty() && (std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_') &&
           std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}
}  // namespace

std::vector<TriggerNode> importLiftGlobals(std::string& eps, size_t headEnd, const std::string& others) {
    struct Global {
        std::string name;
        TriggerVariable::Kind kind;
        std::string initial;
        std::vector<std::string> items;
        size_t line = 0;  // its declaration's line (the place of its first letter)
        bool list = false;
    };
    std::vector<Global> found;
    std::map<std::string, int> declared;
    // The lines at the level of the file: depth 0 at their start.
    headEnd = std::min(headEnd, eps.size());
    int depth = 0;
    bool inComment = false;  // (in a /* */ comment at the line's start)
    for (size_t at = 0; at < headEnd;) {
        size_t end = eps.find('\n', at);
        if (end == std::string::npos || end > headEnd) end = headEnd;
        std::string line = eps.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trimmed(line);
        if (depth == 0 && !inComment) {
            const auto decl = [&](const char* kw) { return t.rfind(kw, 0) == 0 && t.size() > 1 && t.back() == ';'; };
            if (decl("var ")) {
                const std::string body = trimmed(t.substr(4, t.size() - 5));
                const size_t eq = body.find('=');
                if (eq == std::string::npos) {  // var A, B, C;
                    std::stringstream in(body);
                    std::vector<std::string> names;
                    bool ok = true;
                    for (std::string n; std::getline(in, n, ',');) ok = ok && plainName(trimmed(n)), names.push_back(trimmed(n));
                    if (ok)
                        for (const auto& n : names) found.push_back({n, TriggerVariable::Kind::Number, "0", {}, at});
                } else if (plainName(trimmed(body.substr(0, eq))) && plainInt(body.substr(eq + 1)) && body.find(',') == std::string::npos) {
                    found.push_back({trimmed(body.substr(0, eq)), TriggerVariable::Kind::Number, trimmed(body.substr(eq + 1)), {}, at});
                }
            } else if (decl("const ")) {
                const std::string body = trimmed(t.substr(6, t.size() - 7));
                const size_t eq = body.find('=');
                const std::string name = eq == std::string::npos ? "" : trimmed(body.substr(0, eq)), v = eq == std::string::npos ? "" : trimmed(body.substr(eq + 1));
                if (plainName(name)) {
                    if (plainInt(v)) {
                        found.push_back({name, TriggerVariable::Kind::Constant, v, {}, at});
                    } else if (v == "PVariable()") {
                        found.push_back({name, TriggerVariable::Kind::PerPlayer, "", {}, at});
                    } else if (v.size() > 2 && v.front() == '[' && v.back() == ']') {
                        std::stringstream in(v.substr(1, v.size() - 2));
                        std::vector<std::string> items;
                        bool ok = true;
                        for (std::string x; std::getline(in, x, ',');) ok = ok && plainInt(x), items.push_back(trimmed(x));
                        if (ok && items.size() == 8) found.push_back({name, TriggerVariable::Kind::PerPlayer, "", items, at, true});
                    }
                }
            }
        }
        // (the depth after this line, past strings and comments)
        for (size_t i = 0; i < line.size(); ++i) {
            const char c = line[i];
            if (inComment) {
                if (c == '*' && i + 1 < line.size() && line[i + 1] == '/') inComment = false, ++i;
            } else if (c == '"' || c == '\'') {
                size_t e = i + 1;
                while (e < line.size() && line[e] != c) e += line[e] == '\\' ? 2 : 1;
                i = e;
            } else if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') {
                break;
            } else if (c == '/' && i + 1 < line.size() && line[i + 1] == '*') {
                inComment = true, ++i;
            } else if (c == '{') {
                ++depth;
            } else if (c == '}') {
                --depth;
            }
        }
        at = end + 1;
    }
    for (const auto& g : found) ++declared[g.name];

    // Which of them can be StarDraft's: each use is one Build's name can take.
    // Not: a name that StarDraft's expressions or variables keep for themselves, one that is also a field (after a "."),
    // or one that other code names.
    static const std::set<std::string> reserved = {"counter", "current", "name", "tbl"};  // (and the functions of expressions)
    std::set<std::string> fields;
    for (size_t i = eps.find('.'); i != std::string::npos; i = eps.find('.', i + 1)) {
        size_t a = i + 1;
        while (a < eps.size() && (eps[a] == ' ' || eps[a] == '\t')) ++a;
        size_t e = a;
        while (e < eps.size() && (std::isalnum(static_cast<unsigned char>(eps[e])) || eps[e] == '_')) ++e;
        if (e > a) fields.insert(eps.substr(a, e - a));
    }
    std::map<std::string, bool> ok;
    for (const auto& g : found) {
        const bool player = g.name.size() == 2 && (g.name[0] == 'P' || g.name[0] == 'p') && g.name[1] >= '1' && g.name[1] <= '8';
        ok[g.name] = declared[g.name] == 1 && g.name.rfind("ClassicTriggerExec", 0) != 0 && !usesName(others, g.name) && !reserved.count(g.name) &&
                     exprFunctionValues(g.name) < 0 && !player && !fields.count(g.name);
    }
    // The functions whose own values or variables have a global's name: there the name is theirs, and it stays as it is.
    struct Scope {
        size_t from, to;
        std::set<std::string> names;
    };
    std::vector<Scope> scopes;
    {
        std::vector<std::pair<size_t, size_t>> words;
        eachNameAt(eps, [&](size_t at, size_t n) { words.push_back({at, n}); });
        const auto word = [&](size_t k) { return eps.substr(words[k].first, words[k].second); };
        for (size_t k = 0; k + 1 < words.size(); ++k) {
            if (word(k) != "function" || words[k].first >= headEnd) continue;  // (the file's own functions: the triggers' are the import's)
            size_t p = eps.find('(', words[k + 1].first);
            if (p == std::string::npos) continue;
            const size_t pe = eps.find(')', p);
            if (pe == std::string::npos) continue;
            Scope s{p, pe + 1, {}};
            for (size_t q = k + 2; q < words.size() && words[q].first < pe; ++q) {  // a value's name: the first name after ( or ,
                size_t b = words[q].first;
                while (b > 0 && (eps[b - 1] == ' ' || eps[b - 1] == '\t' || eps[b - 1] == '\n' || eps[b - 1] == '\r')) --b;
                if (b > 0 && (eps[b - 1] == '(' || eps[b - 1] == ',')) s.names.insert(word(q));
            }
            size_t b = pe + 1;
            while (b < eps.size() && std::isspace(static_cast<unsigned char>(eps[b]))) ++b;
            if (b < eps.size() && eps[b] == ':') b = eps.find('{', b);  // (a return type)
            std::vector<std::pair<size_t, size_t>> blocks;  // each { } in the function: its open and close
            if (b != std::string::npos && b < eps.size() && eps[b] == '{') {
                int depth = 0;
                std::vector<size_t> open;
                size_t e = b;
                for (e = b; e < eps.size(); ++e) {
                    const char ch = eps[e];
                    if (ch == '"' || ch == '\'') {
                        size_t z = e + 1;
                        while (z < eps.size() && eps[z] != ch) z += eps[z] == '\\' ? 2 : 1;
                        e = z;
                    } else if (ch == '/' && e + 1 < eps.size() && eps[e + 1] == '/') {
                        e = eps.find('\n', e);
                        if (e == std::string::npos) e = eps.size();
                    } else if (ch == '/' && e + 1 < eps.size() && eps[e + 1] == '*') {
                        e = eps.find("*/", e + 2);
                        if (e == std::string::npos) e = eps.size();
                        else ++e;
                    } else if (ch == '{') {
                        ++depth, open.push_back(e);
                    } else if (ch == '}') {
                        if (!open.empty()) blocks.push_back({open.back(), e}), open.pop_back();
                        if (--depth == 0) break;
                    }
                }
                s.to = std::min(e + 1, eps.size());
                // Its variables (var X, const X): from the declaration to the end of its block; a for's own, to the end of
                // the for.
                for (size_t q = k + 2; q + 1 < words.size() && words[q].first < s.to; ++q) {
                    if (words[q].first <= b || (word(q) != "var" && word(q) != "const")) continue;
                    const size_t at = words[q].first;
                    size_t end = s.to;
                    size_t inner = std::string::npos;
                    for (const auto& [o, c] : blocks)
                        if (o < at && c > at && (inner == std::string::npos || o > inner)) inner = o, end = c + 1;
                    size_t p0 = at;
                    while (p0 > 0 && std::isspace(static_cast<unsigned char>(eps[p0 - 1]))) --p0;
                    size_t w0 = p0 > 0 ? p0 - 1 : 0;
                    while (w0 > 0 && std::isspace(static_cast<unsigned char>(eps[w0 - 1]))) --w0;
                    if (p0 > 0 && eps[p0 - 1] == '(' && w0 >= 3 && eps.compare(w0 - 3, 3, "for") == 0) {
                        int pd = 0;
                        size_t c = p0 - 1;
                        for (; c < eps.size(); ++c)
                            if (eps[c] == '(') ++pd;
                            else if (eps[c] == ')' && --pd == 0) break;
                        size_t nb = c + 1;
                        while (nb < eps.size() && std::isspace(static_cast<unsigned char>(eps[nb]))) ++nb;
                        if (nb < eps.size() && eps[nb] == '{') {
                            for (const auto& [o, cl] : blocks)
                                if (o == nb) end = cl + 1;
                        } else {
                            end = std::min(end, eps.find(';', nb) == std::string::npos ? end : eps.find(';', nb) + 1);
                        }
                    }
                    scopes.push_back({at, end, {word(q + 1)}});
                }
            }
            if (!s.names.empty()) scopes.push_back(std::move(s));
        }
    }
    const auto shadowed = [&](size_t at, const std::string& name) {
        return std::any_of(scopes.begin(), scopes.end(), [&](const Scope& s) { return at >= s.from && at < s.to && s.names.count(name); });
    };
    std::set<std::string> taken;
    eachNameAt(eps, [&](size_t at, size_t n) { taken.insert(eps.substr(at, n)); });
    for (auto& [name, good] : ok) good = good && !taken.count("v_" + name);
    std::vector<std::string> before;  // the word before each open bracket ("for", a function's name, ...)
    eachNameAt(eps, [&](size_t at, size_t n) {
        const std::string name = eps.substr(at, n);
        const auto it = ok.find(name);
        if (it == ok.end() || !it->second || shadowed(at, name)) return;
        size_t a = at, b = at + n;
        while (a > 0 && (eps[a - 1] == ' ' || eps[a - 1] == '\t')) --a;
        while (b < eps.size() && (eps[b] == ' ' || eps[b] == '\t')) ++b;
        const bool assigns = b < eps.size() && eps[b] == '=' && (b + 1 >= eps.size() || eps[b + 1] != '=');
        if (assigns && a > 0 && eps[a - 1] == ',') it->second = false;  // f(a, X = 1): a value's name
        if (assigns && a > 0 && eps[a - 1] == '(') {
            size_t w = a - 1;
            while (w > 0 && (eps[w - 1] == ' ' || eps[w - 1] == '\t')) --w;
            if (!(w >= 3 && eps.compare(w - 3, 3, "for") == 0)) it->second = false;
        }
    });
    for (const auto& g : found)
        if (g.list && ok[g.name])  // a list for each player: each use takes an item
            eachNameAt(eps, [&](size_t at, size_t n) {
                if (eps.compare(at, n, g.name) != 0 || n != g.name.size() || (at >= g.line && at < eps.find('\n', g.line)) || shadowed(at, g.name)) return;
                size_t b = at + n;
                while (b < eps.size() && (eps[b] == ' ' || eps[b] == '\t')) ++b;
                if (b >= eps.size() || eps[b] != '[') ok[g.name] = false;
            });

    // A line with a name that stays keeps all of its names ("var a, b;").
    for (const auto& g : found)
        if (!ok[g.name])
            for (const auto& h : found)
                if (h.line == g.line) ok[h.name] = false;

    std::vector<TriggerNode> out;
    std::set<size_t> lines;
    for (const auto& g : found) {
        if (!ok[g.name]) continue;
        TriggerNode v = TriggerSet::newVariable(g.name, g.kind);
        v.variable.initial = g.kind == TriggerVariable::Kind::PerPlayer ? "" : g.initial;
        if (!g.items.empty()) v.variable.playerValues = g.items;
        out.push_back(v);
        lines.insert(g.line);
    }
    if (out.empty()) return out;
    // The new text: the declarations' lines out (a line with some names that stay keeps them), each use renamed.
    std::string text;
    size_t last = 0;
    std::vector<std::pair<size_t, size_t>> cut;  // the lines to drop
    for (size_t l : lines) {
        size_t e = eps.find('\n', l);
        cut.push_back({l, e == std::string::npos ? eps.size() : e + 1});
    }
    std::vector<std::pair<size_t, size_t>> uses;
    eachNameAt(eps, [&](size_t at, size_t n) {
        const auto it = ok.find(eps.substr(at, n));
        if (it != ok.end() && it->second && !shadowed(at, it->first)) uses.push_back({at, n});
    });
    size_t c = 0, u = 0;
    while (last < eps.size()) {
        if (c < cut.size() && cut[c].first <= last) {
            last = std::max(last, cut[c].second);
            while (u < uses.size() && uses[u].first < last) ++u;
            ++c;
            continue;
        }
        const size_t nextCut = c < cut.size() ? cut[c].first : eps.size();
        if (u < uses.size() && uses[u].first < nextCut) {
            text += eps.substr(last, uses[u].first - last) + "v_" + eps.substr(uses[u].first, uses[u].second);
            last = uses[u].first + uses[u].second;
            ++u;
            continue;
        }
        text += eps.substr(last, nextCut - last);
        last = nextCut;
    }
    eps = text;
    return out;
}

bool ee3ClassicTriggerSet(const std::string& epsIn, const std::string& fileName, const std::vector<Ee3ClassicTrigger>& triggers, ImportBlockMapper& mapper,
                          TriggerSet& set, std::string& mainEps, int& made, std::vector<std::string>& problems, const std::string& others) {
    made = 0;
    const std::string fnHead = "function ClassicTriggerExec(){";
    // The file's plain globals as the project's variables (with cp, the player whose triggers run, when the code reads it).
    std::string eps = epsIn;
    std::vector<TriggerNode> globals;
    // EUD Editor 3's cp: declared here. When the file has a cp of its own (which EUD Editor 3's cp hides in the
    // triggers), the triggers' cp gets another name.
    bool cpMade = false;
    std::string cpName = "cp";
    if (const size_t f0 = eps.find(fnHead); f0 != std::string::npos) {
        if (usesName(eps.substr(f0), "cp")) {
            if (usesName(eps.substr(0, f0), "cp")) {
                std::set<std::string> taken;
                eachNameAt(eps, [&](size_t at, size_t n) { taken.insert(eps.substr(at, n)); });
                for (int k = 2; taken.count(cpName) || taken.count("v_" + cpName); ++k) cpName = "cp_" + std::to_string(k);
                std::string text = eps.substr(0, f0);
                size_t last = f0;
                eachNameAt(eps, [&](size_t at, size_t n) {
                    if (at < f0 || eps.compare(at, n, "cp") != 0 || n != 2) return;
                    text += eps.substr(last, at - last) + cpName;
                    last = at + n;
                });
                eps = text + eps.substr(last);
            }
            eps.insert(0, "// The player whose triggers run (EUD Editor 3: cp)\nvar " + cpName + " = 0;\n"), cpMade = true;
        }
        globals = importLiftGlobals(eps, eps.find(fnHead), others + "\n" + identOf(fileName) + "_code\n");
    }
    mapper.setVariables(globals);
    const bool cpVar = cpMade && std::any_of(globals.begin(), globals.end(), [&](const TriggerNode& v) { return v.name == cpName; });
    const size_t fn = eps.find(fnHead);
    if (fn == std::string::npos) return problems.push_back("classic triggers: the code has no ClassicTriggerExec"), false;
    const size_t fnEnd = closeOf(eps, fn + fnHead.size() - 1);
    if (fnEnd == std::string::npos) return problems.push_back("classic triggers: ClassicTriggerExec does not end"), false;

    // The parts of each trigger, for each player, in the order the code runs them.
    std::map<size_t, std::map<int, Copy>> copies;
    std::vector<std::pair<int, size_t>> order;  // (player, trigger)
    {
        const std::string body = eps.substr(fn, fnEnd - fn);
        int player = -1;
        Copy* cur = nullptr;
        for (size_t at = body.find("/*@sd:"); at != std::string::npos; at = body.find("/*@sd:", at)) {
            const size_t close = body.find("*/", at + 6);
            if (close == std::string::npos) return problems.push_back("classic triggers: a mark does not end"), false;
            const std::string mark = body.substr(at + 6, close - at - 6);
            at = close + 2;
            if (mark.rfind("p ", 0) == 0) {
                player = std::atoi(mark.c_str() + 2), cur = nullptr;
                continue;
            }
            if (mark.rfind("t ", 0) == 0) {
                const size_t t = size_t(std::atoll(mark.c_str() + 2));
                if (player < 0 || player > 7 || t >= triggers.size() || copies[t].count(player))
                    return problems.push_back("classic triggers: the marks are not in order"), false;
                cur = &copies[t][player];
                order.push_back({player, t});
                continue;
            }
            const size_t end = body.find("/*@sd:e*/", at);
            if (!cur || end == std::string::npos || mark.size() != 1) return problems.push_back("classic triggers: a part has no trigger"), false;
            std::string part = body.substr(at, end - at);
            at = end + 9;
            switch (mark[0]) {
            case 'c': cur->conditions.push_back(trimmed(part)); break;
            case 'a': cur->actions.push_back(trimmed(part)); break;
            case 'x': cur->text = part; break;
            case 'w': cur->whole = part; break;
            default: return problems.push_back("classic triggers: a mark of an unknown kind"), false;
            }
        }
    }

    // The file's level: the imports and the variables before ClassicTriggerExec; after it, its other functions.
    std::string header = eps.substr(0, fn), imports, other;
    {
        std::istringstream in(header);
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            (trimmed(line).rfind("import ", 0) == 0 ? imports : other) += line + "\n";
        }
    }
    std::string before, start, cycle;  // the rest of beforeTriggerExec (before the classic triggers run: unlikely), onPluginStart, afterTriggerExec
    std::string after;                 // beforeTriggerExec's code after the classic triggers
    {
        const std::string rest = eps.substr(fnEnd);
        size_t i = 0;
        while (i < rest.size()) {
            const size_t f = rest.find("function ", i);
            const size_t open = f == std::string::npos ? std::string::npos : rest.find('{', f);
            const size_t endf = open == std::string::npos ? std::string::npos : closeOf(rest, open);
            if (f == std::string::npos || endf == std::string::npos) {
                other += rest.substr(i);
                break;
            }
            other += rest.substr(i, f - i);
            const std::string name = trimmed(rest.substr(f + 9, rest.find('(', f) - f - 9));
            const std::string inside = rest.substr(open + 1, endf - open - 2);
            if (name == "beforeTriggerExec") {
                const size_t call = inside.find("ClassicTriggerExec();");
                before += trimmed(call == std::string::npos ? inside : inside.substr(0, call));
                if (call != std::string::npos) after += trimmed(inside.substr(call + 21));
            } else if (name == "onPluginStart") {
                start += trimmed(inside);
            } else if (name == "afterTriggerExec") {
                cycle += trimmed(inside);
            } else {
                other += rest.substr(f, endf - f);
            }
            i = endf;
        }
    }

    bool cp = false;  // the code reads cp (EUD Editor 3: the player whose triggers run, a constant in each player's part)
    for (const auto& [t, byPlayer] : copies)
        for (const auto& [p, c] : byPlayer) cp = cp || usesName(c.all(), cpVar ? "v_" + cpName : cpName);

    // Definitions / <file>: its code, and its triggers; Before the map's triggers: each player's triggers, in their order.
    TriggerNode folder = TriggerSet::newFolder(fileName);
    std::set<std::string> names;
    std::function<void(const TriggerNode&)> taken = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) names.insert(n.name);
        for (const auto& c : n.children) taken(c);
    };
    taken(set.roots[0]);
    auto unique = [&](std::string n) {
        std::string u = n;
        for (int k = 2; names.count(u); ++k) u = n + " (" + std::to_string(k) + ")";
        names.insert(u);
        return u;
    };
    {
        TriggerNode code = TriggerSet::newVariable(identOf(fileName) + "_code", TriggerVariable::Kind::Code);
        code.comment = "EUD Editor 3's " + fileName + ": its imports, variables and functions, which its triggers use";
        code.variable.initial = imports + other;
        if (!globals.empty()) {
            TriggerNode f = TriggerSet::newFolder("Variables");
            f.children = globals;
            folder.children.push_back(f);
        }
        folder.children.push_back(code);
    }
    std::map<std::pair<int, size_t>, std::string> runName;  // (player, trigger): the trigger in Definitions that runs
    TriggerNode flags = TriggerSet::newFolder("Once for each player");  // (after the triggers)
    std::set<std::string> flagNames;
    for (const TriggerNode& g : globals) flagNames.insert(g.name);
    for (const auto& [t, byPlayer] : copies) {
        const Ee3ClassicTrigger& info = triggers[t];
        std::string base = trimmed(info.name.substr(0, info.name.find('\n')));
        if (base.empty()) base = "Trigger " + std::to_string(t + 1);
        bool shared = byPlayer.size() > 1;
        for (const auto& [p, c] : byPlayer) shared = shared && c == byPlayer.begin()->second && !keepsState(c.all());
        std::vector<std::vector<int>> groups;
        if (shared || byPlayer.size() == 1) {
            groups.push_back({});
            for (const auto& [p, c] : byPlayer) groups.back().push_back(p);
        } else {
            for (const auto& [p, c] : byPlayer) groups.push_back({p});
        }
        for (const auto& players : groups) {
            const Copy& c = byPlayer.at(players[0]);
            const std::string name = unique(groups.size() > 1 ? base + " (Player " + std::to_string(players[0] + 1) + ")" : base);
            TriggerNode node = TriggerSet::newTrigger(name);
            node.comment = info.name.find('\n') != std::string::npos ? info.name : std::string();
            node.conditions.clear();
            const TriggerCall always = TriggerCall::make(*TriggerDef::find("cond.always"));
            if (!c.whole.empty()) {
                node.conditions = {always};
                node.actions = mapper.actions(c.whole);
            } else if (info.onlyCode) {
                node.conditions = {always};
                if (!trimmed(c.text).empty()) node.actions = mapper.actions(c.text);
            } else {
                std::vector<TriggerCall> conds, acts;
                for (const auto& x : c.conditions) conds.push_back(mapper.condition(x));
                for (const auto& x : c.actions)
                    for (const TriggerCall& a : mapper.actions(x)) acts.push_back(a);
                if (!info.preserved) {
                    if (players.size() > 1) {  // once for each player: a flag for each player
                        const std::string flag = importUniqueIdent(name + "_done", flagNames);
                        TriggerNode v = TriggerSet::newVariable(flag, TriggerVariable::Kind::PerPlayer);
                        v.comment = "1 when \"" + name + "\" ran for the player (EUD Editor 3: a trigger that is not preserved runs once)";
                        flags.children.push_back(v);
                        TriggerCall test = TriggerCall::make(*TriggerDef::find("cond.compare"));
                        const TriggerDef* cd = TriggerDef::find("cond.compare");
                        test.args[size_t(cd->param("a"))] = flag, test.args[size_t(cd->param("cmp"))] = "==", test.args[size_t(cd->param("b"))] = "0";
                        conds.insert(conds.begin(), test);
                        TriggerCall set1 = TriggerCall::make(*TriggerDef::find("act.setvar"));
                        const TriggerDef* sd = TriggerDef::find("act.setvar");
                        set1.args[size_t(sd->param("var"))] = flag, set1.args[size_t(sd->param("mod"))] = "SetTo", set1.args[size_t(sd->param("value"))] = "1";
                        acts.push_back(set1);
                    } else {  // once
                        TriggerCall once = TriggerCall::make(*TriggerDef::find("act.once"));
                        once.lists[0] = acts;
                        acts = {once};
                    }
                }
                if (conds.empty()) conds.push_back(always);
                if (trimmed(c.text).empty()) {
                    node.conditions = conds, node.actions = acts;
                } else {  // code before the conditions: it, then an If
                    TriggerCall iff = TriggerCall::make(*TriggerDef::find("act.ifthen"));
                    iff.lists[0] = conds, iff.lists[1] = acts;
                    node.conditions = {always};
                    node.actions = mapper.actions(c.text);
                    node.actions.push_back(iff);
                }
            }
            folder.children.push_back(node);
            ++made;
            for (int p : players) runName[{p, t}] = name;
        }
    }
    if (!flags.children.empty()) folder.children.push_back(flags);
    set.roots[0].children.push_back(folder);

    TriggerNode runs = TriggerSet::newTrigger(unique(fileName + ": each player's triggers"));
    runs.comment = "EUD Editor 3 runs the classic triggers before the map's triggers: Player 1's in their order, then Player 2's, ...";
    if (!before.empty()) runs.actions.push_back(ImportBlockMapper::rawAction(before));
    for (int p = 0; p < 8; ++p) {
        TriggerCall loop = TriggerCall::make(*TriggerDef::find("act.foreachplayer"));
        loop.args[0] = "P" + std::to_string(p + 1);
        if (cp && cpVar) {
            const TriggerDef* sd = TriggerDef::find("act.setvar");
            TriggerCall setCp = TriggerCall::make(*sd);
            setCp.args[size_t(sd->param("var"))] = cpName, setCp.args[size_t(sd->param("mod"))] = "SetTo", setCp.args[size_t(sd->param("value"))] = "current player";
            loop.lists[0].push_back(setCp);
        } else if (cp) {
            loop.lists[0].push_back(ImportBlockMapper::rawAction(cpName + " = getcurpl();"));
        }
        for (const auto& [pl, t] : order)
            if (pl == p) {
                TriggerCall run = TriggerCall::make(*TriggerDef::find("act.runtrigger"));
                run.args[0] = runName[{pl, t}];
                loop.lists[0].push_back(run);
            }
        if (loop.lists[0].size() > (cp ? 1u : 0u)) runs.actions.push_back(loop);
    }
    if (!after.empty()) {  // (EUD Editor 3 runs it with the last player in the game as the current player: For each player gives it back)
        runs.actions.push_back(ImportBlockMapper::rawAction("for (var p = 0; p < 8; p++) {\n    if (playerexist(p)) {\n        setcurpl(p);\n    }\n}"));
        for (const TriggerCall& a : mapper.actions(after)) runs.actions.push_back(a);
    }
    set.roots[3].children.push_back(runs);
    if (!start.empty()) {
        TriggerNode n = TriggerSet::newTrigger(unique(fileName + ": map start"));
        n.actions = mapper.actions(start);
        set.roots[1].children.push_back(n);
    }
    if (!cycle.empty()) {
        TriggerNode n = TriggerSet::newTrigger(unique(fileName + ": every trigger cycle"));
        n.actions = mapper.actions(cycle);
        set.roots[2].children.push_back(n);
    }
    // What stays in the file: its imports (it comes before generated/triggers.eps in the build, so that the triggers find
    // the modules).
    mainEps = "// EUD Editor 3's " + fileName + ": its triggers are in the Triggers workspace now (Definitions / " + fileName +
              "). Its imports stay here: this file comes before the triggers' code in the build, so that they find these modules.\n" + imports;
    return true;
}

}  // namespace stardraft
