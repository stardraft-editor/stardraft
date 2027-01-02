// Cosmonarchy BW maps (src/mods/cmbw.cpp): the mod's tile groups' terrains, the isometric brush's mod tiles, CRIG word
// lists, and an Askosi player saved and opened again. A standard tileset gets none of the mod's tables.
//
// usage: cmbw_test <Cosmonarchy install (the folder with mpq\)> <a Cosmonarchy map> <scratch dir> [Remastered install]
//        cmbw_test --crigs (only the checks of the trigger comment commands: no game data)
//        cmbw_test --crigs <folder of maps> (the command lines of the maps that the editor marks)

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>

#include "stardraft/classic_triggers.h"
#include "stardraft/dat_extras.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/isom.h"
#include "stardraft/isom_core.h"
#include "stardraft/map_file.h"
#include "stardraft/mods/cmbw.h"
#include "stardraft/mods/cmbw_table_edit.h"
#include "stardraft/mods/terrain_rules.h"
#include "stardraft/mods/tile_join.h"
#include "stardraft/strings.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond, msg)                                                          \
    do {                                                                          \
        bool ok_ = (cond);                                                        \
        std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", std::string(msg).c_str()); \
        std::fflush(stdout);                                                      \
        if (!ok_) ++failures;                                                     \
    } while (0)

// The trigger comment commands (CRIGs): their values and lines. No game data.
void crigChecks() {
    {  // Variables ("$name") in the values that the mod reads as numbers (MOD-45, MOD-99).
        cmbw::CrigMapInfo info;
        info.variables = {{"count", 1}, {"Who", 1}, {"label", 2}, {"either", 3}}, info.variablesKnown = true, info.unitTypes = 228, info.locations = {"anywhere", "base"};
        const auto bad = [&](const char* text) {  // (how many of its values are marked)
            const cmbw::CrigLine l = cmbw::parseCrigLine(text);
            int n = 0;
            for (size_t k = 0; k < l.values.size(); ++k) n += !cmbw::crigValueProblem(l, k, info).empty();
            return l.command ? n : -1;
        };
        CHECK(bad("kill Anywhere $Who $count $count $count") == 0, "variables for a player, a unit, a number, true or false");
        CHECK(bad("wait $count") == 0 && bad("music_volume $count $count") == 0, "variables for times and decimals");
        CHECK(bad("condition unit_count Anywhere $Who $count >= $count") == 0, "a variable after an operator");
        CHECK(bad("move_location base ($count $count)") <= 0, "variables in a place");
        CHECK(bad("wait $missing") == 1 && bad("wait $Count") == 1, "a variable that the map does not make, or in another case");
        CHECK(bad("kill Anywhere $Who $count $count maybe") == 1, "a value that is not true or false stays marked");
        CHECK(bad("print \"costs $5\"") == 0, "a $ in a text is no variable");
        info.variablesKnown = false;
        CHECK(bad("wait $missing") == 0, "not known: not marked");
        info.variablesKnown = true;
        // (the rest of a line, where the command reads numbers or a condition there; a recolor's stops; a word's number)
        const auto rest = [&](const char* text) { return !cmbw::crigRestProblem(cmbw::parseCrigLine(text), info).empty(); };
        CHECK(bad("var x = $missing") == 1 && bad("var x += $missing") == 1 && bad("var x = random 1 $missing") == 1 && bad("timer t = $missing") == 1 &&
                  bad("var x = $count") == 0 && bad("var x = random $count 5") == 0 && bad("var x toggle") == 0,
              "a variable that the map does not make, in what var and timer set");
        CHECK(rest("wait_until var count >= $missing") && rest("exit_if unit_count Nowhere 1 men >= 1") && !rest("wait_until var count >= $count") &&
                  !rest("exit_if camera Base"),
              "the values of a condition after wait_until or exit_if");
        CHECK(bad("recolor ($missing 1 1 1 1) 2") == 1 && bad("recolor ($count 1 1 1 1) $count") == 0 && rest("recolor (1 1 1 1 1) (1 1 1 1 1) $missing"),
              "variables in a recolor");
        CHECK(bad("set_race 1 $missing") == 1 && bad("set_race 1 $count") == 0, "a variable for a word");
        CHECK(!rest("wait 1s costs $5") && !rest("print \"a\" \"$5\""), "what the game does not read is not marked");
        info.variables["a.b"] = 1;
        CHECK(bad("wait $a.b") == 0 && bad("wait $a") == 1, "a variable's name can have a dot");
        CHECK(bad("set_cheats_allowed 0x1") == 0 && bad("set_cheats_allowed 0x5") == 1 && bad("playlist_loop 0x0") == 0 && bad("set_player_unit_name 1 0xFFF Guard") == 1,
              "hexadecimal numbers");
        CHECK(bad("kill Nowhere 1 men 5 true") == 1 && bad("kill 0x5 1 men 5 true") == 0, "a location by its name or its number");
    }
    {  // Texts in variables, calculations and format (MOD-126).
        cmbw::CrigMapInfo info;
        info.variables = {{"n", 1}, {"m", 1}, {"label", 2}, {"either", 3}}, info.variablesKnown = true, info.locations = {"anywhere"};
        const auto problem = [&](const std::string& text) {
            const cmbw::CrigLine l = cmbw::parseCrigLine(text);
            for (size_t k = 0; k < l.values.size(); ++k)
                if (const std::string p = cmbw::crigValueProblem(l, k, info); !p.empty()) return p;
            return std::string(l.command && l.rest.empty() ? "" : "no command, or a rest");
        };
        for (const char* ok : {"var x = $n + $m * 2", "var x = ($n + $m) / 2", "var x += ($n - 1) * 10", "var x = -($n)", "var x = -5 % 2", "var x = .5", "var x = 0x1F",
                               "var x = \"Level: \" + $n", "var x += \" / \" + $m", "var x = \"Total: \" + (2 + 3)", "var x = $either * 2", "var x = \"a  (b\"",
                               "var x = random 1 $n", "var x floor", "var x unset", "timer t = 1m30s", "timer t = random 5s 10s", "timer t += $n", "print $label", "print \"$nothing\"",
                               "print $either", "format x \"Level: {}\" $n", "format x \"{1} / {0:.2f} {{}}\" $n ($m + 1)", "format x $label $n", "format x \"plain\"",
                               "bank_link_var b v \"none\"", "campaign_link_var v 1.5", "condition var label == \"Mission ready\"", "condition var n >= 3.5",
                               "condition var label != $either", "condition var label *", "condition var n === 0", "wait 5s",
                               "condition var label \"Ready\"", "condition var label \"$5\"", "var x = -0x10", "timer t = 24t", "timer t = 1.5", "var either += \"a\"",
                               "var label += 5", "var label unset", "format x \"{} {}\" -($n + 1) \"a b\"",
                               "var x = [player_minerals 1] + [player_gas 1]", "var x = [player_minerals $n]+[PLAYER_GAS 13]", "var x = [player_gas (1 + 1)] * 50%", "var x = [player_gas [player_gas 1]]",
                               "var x = \"Time: \" + [elapsed_time]", "var x = -25%", "bank_link_var b v [elapsed_time ]", "format x \"{} {}\" [player_minerals 13] 50%",
                               "condition unit_vital_stat Anywhere 1 * >= 1 hitpoints <= 50% * [unit_max_health]", "condition unit_vital_stat Anywhere 1 * >= 1 shields *",
                               "condition unit_kills Anywhere 1 * 1 < [unit_kills] + 1.5", "condition unit_kills Anywhere 1 * 1 $n", "condition unit_kills Anywhere 1 * 1 >= 5",
                               "set_unit_vital_stat Anywhere 1 * 0 hitpoints = 50% * [unit_max_health]", "set_unit_vital_stat Anywhere 1 * 0 energy *= 50%",
                               "set_unit_vital_stat Anywhere 1 * 0 shields = 65535", "set_unit_kills Anywhere 1 * 0 += ($n + 1) / 2",
                               "set_unit_vital_stat Anywhere 1 * 0 hitpoints = [unit_max_health]*50%", "condition unit_vital_stat Anywhere 1 * 1 shields <= [unit_max_shields]*50%",
                               "set_unit_kills Anywhere 1 * 0 [unit_kills] + 1", "set_unit_kills Anywhere 1 * 0 5", "set_unit_vital_stat Anywhere 1 * 0 hitpoints =50% * [unit_max_health]",
                               "condition var n >= ($m)", "condition var n >= (5)", "condition var n >= ( 5 )", "condition var n >= -5", "set_unit_vital_stat Anywhere 1 * 0 energy = 0%", "var x = [player_minerals (4 + 4)]", "var x = [player_minerals 1.5]"})
            CHECK(problem(ok).empty(), std::string(ok) + ": " + problem(ok));
        for (const char* wrong : {"var x = $n +", "var x = ($n + 1", "var x = $n %2", "var x = $n*2", "var x = 5 + \"a\"", "var x = \"a\" * 2", "var x -= \"a\"", "var x = ready",
                                  "var x = 1.2.3", "var x = 5 6", "var x = random 1", "var x = $label * 2", "var x = \"open", "var x jump", "timer t = \"5\"", "timer t = $label", "wait $label",
                                  "print $n", "print $gone", "format x \"{} {}\" $n", "format x \"{}\"", "format x \"{0} {}\" $n $m", "format x \"a } b\"", "format x \"{\" $n",
                                  "bank_link_var b v none", "condition var label >= \"a\"", "condition var label == 3", "condition var n == \"a\"", "condition var n > $label",
                                  "timer t = $n + 5", "timer t = abc", "timer t = random 5s", "timer t = $n+5", "format x \"{}\" ready", "format x \"{}\" 5+3",
                                  "format x \"{} {}\" -($n + 1)", "var n += \" points\"", "var label -= 5", "var label floor", "var label toggle",
                                  "var x = [player_minerals]", "var x = [player_minerals 9]", "var x = [player_minerals 1", "var x = [player_minerals 1 2]", "var x = [player_minerals \"a\"]",
                                  "var x = [minerals 1]", "var x = [unit_health]", "var x = $n%", "var x = 5%2", "var label -= [elapsed_time]", "timer t = [elapsed_time]",
                                  "condition var n >= [player_minerals 1]", "condition var n >= 50%", "condition unit_kills Anywhere 1 * 1 >= random 1 2",
                                  "condition unit_kills Anywhere 1 * 1 >= \"a\"", "condition unit_kills Anywhere 1 * 1 >=", "condition unit_kills Anywhere 1 * 1 * 5",
                                  "condition unit_vital_stat Anywhere 1 * >= 1 hitpoints <= 50%", "set_unit_vital_stat Anywhere 1 * 0 shields = 100%",
                                  "set_unit_kills Anywhere 1 * 0 |= 3", "set_unit_kills Anywhere 1 * 0 = $label",
                                  "condition unit_kills Anywhere 1 * 1 === 5", "condition unit_kills Anywhere 1 * 1 >== 5", "var x = random [elapsed_time] 5", "var x = random 1 50%",
                                  "var x = [player_minerals 50%]", "var x = [player_minerals 0.5]", "var x = [player_minerals (9)]", "condition var n >= ($m + 1)",
                                  "condition var label == (\"Ready\")", "condition var label == ($label)", "condition var n == ()", "set_unit_vital_stat Anywhere 1 * 0 energy = (50%)"})
            CHECK(!problem(wrong).empty(), std::string(wrong) + " is marked");
        for (const char* same : {"var x = \"a  b\" + $n", "format x \"{}  {}\" $n  $m", "condition unit_kills Anywhere 1 * 1 >= 50% * [unit_kills]", "timer t toggle", "bank_link_var b v \"two  spaces\""})
            CHECK(cmbw::crigLineText(cmbw::parseCrigLine(same)) == same, std::string(same) + " writes the same");
        CHECK(cmbw::crigLineText(cmbw::parseCrigLine("set_unit_kills Anywhere 1 * 0 5")) == "set_unit_kills Anywhere 1 * 0 = 5" &&
                  cmbw::crigValueProblem(cmbw::parseCrigLine("set_unit_vital_stat Anywhere 1 * 0 1 = 100%"), 6, info).find("[unit_max_shields]") != std::string::npos,
              "no operator is =, and a percent's hint names the maximum");
        const cmbw::CrigLine note = cmbw::parseCrigLine("var x toggle # switch");
        CHECK(note.values.size() == 2 && note.rest == "# switch", "after toggle the rest is no value");
        for (const cmbw::CrigCommand& c : cmbw::crigCommands())
            if (c.names.front() == "format") {
                cmbw::CrigLine l = cmbw::parseCrigLine("format x \"a\"");
                l.values.push_back(cmbw::crigFirstValue(c, c.args[2]));
                CHECK(cmbw::crigLineText(l) == "format x \"a\"", "format's values start empty");
            }
        {  // What the variables of a map have, also from each other, in any order.
            Chk chk;
            StringTable strings = StringTable::read(chk);
            ClassicTriggers t;
            ClassicTrigger tr;
            ClassicAction a;
            a.type = 47;
            a.text = strings.add("var b = 5\r\nvar a = 0\r\nvar a = $b\r\nvar b = \"x\"\r\nformat f \"{}\" $a\r\nvar g = $f\r\nvar n = $a * 2\r\nbank_link_var k free");
            tr.addAction(a);
            t.triggers.push_back(tr);
            strings.write(chk);
            writeClassicTriggers(chk, t);
            const cmbw::CrigMapInfo m = cmbw::crigMapInfo(chk, 228);
            auto type = [&](const char* n) { return int(m.variableType(n)); };
            CHECK(type("a") == 0 && type("b") == 0 && type("f") == 2 && type("g") == 2 && type("n") == 1 && type("free") == 0 && m.variables.count("free"), "what the variables have");
        }
        const cmbw::CrigLine toggle = cmbw::parseCrigLine("var x toggle"), set = cmbw::parseCrigLine("var x =");
        CHECK(!cmbw::crigArgShown(toggle, 2) && cmbw::crigArgShown(set, 2), "toggle has no value, = needs one");
        for (const cmbw::CrigCommand& c : cmbw::crigCommands())
            if (c.names.front() == "var" && c.kind == "action") CHECK(cmbw::crigNewLine(c) == "var name = 0", "a new var line: " + cmbw::crigNewLine(c));
    }
    {  // The examples of the mod's 0.12.0-dev.1: a map with them has no problem, and each line writes the same (MOD-140).
        const std::vector<std::string> lines = {
            "var squad_size = 4", "var delay = 0.5", "wait $delay", "set_unit_vital_stat \"Hospital\" 13 men $squad_size Hitpoints += 10",
            "var level = 3", "var reward = 7.5 + ($level * 2)", "var reward *= 1.25", "var reward floor", "# reward is now 16",
            "var target = \"Deputy Dad\"", "var objective = \"Defeat \" + $target", "var objective += \" within \" + 10 + \" minutes\"", "objective_set 1 $objective",
            "var victories = 7", "var matches = 10", "format summary \"Wins: {} / {} ({:.1f}%)\" $victories $matches (100 * $victories / $matches)", "print $summary",
            "var budget = [player_minerals 13] + [player_gas 13]", "format status \"Resources: {} | Elapsed: {:.1f}s\" $budget [elapsed_time]", "print $status",
            "# Heal each unit by 10% of its own maximum health", "set_unit_vital_stat \"Hospital\" 13 men 2 Hitpoints += 10% * [unit_max_health]",
            "set_unit_vital_stat \"Hospital\" 13 men 2 Energy += ([unit_max_energy] - [unit_energy]) / 2"};
        Chk chk;
        StringTable strings = StringTable::read(chk);
        ClassicTriggers t;
        ClassicTrigger tr;
        ClassicAction a;
        a.type = 47;
        std::string text;
        for (const std::string& line : lines) text += (text.empty() ? "" : "\r\n") + line;
        a.text = strings.add(text);
        tr.addAction(a);
        t.triggers.push_back(tr);
        strings.write(chk);
        writeClassicTriggers(chk, t);
        cmbw::CrigMapInfo info = cmbw::crigMapInfo(chk, 228);
        info.locations.insert("hospital");
        std::string wrong;
        for (const std::string& p : cmbw::crigValueProblems(chk, info)) wrong += "\n  " + p;
        for (const std::string& p : cmbw::crigProblems(chk)) wrong += "\n  " + p;
        for (const std::string& line : lines)
            if (cmbw::crigLineText(cmbw::parseCrigLine(line)) != line || (line[0] != '#' && !cmbw::parseCrigLine(line).command)) wrong += "\n  not the same: " + line;
        CHECK(wrong.empty(), "the examples of the mod's newest version" + wrong);
        const StringTable read = StringTable::read(chk);
        const ClassicTriggers rows = cmbw::crigCollapse(readClassicTriggers(chk), read);
        StringTable after = read;
        CHECK(encodeClassicTriggers(cmbw::crigExpand(rows, after)) == encodeClassicTriggers(readClassicTriggers(chk)) && after.size() == read.size(), "the Comment stays as it is");
        const std::pair<const char*, int> types[] = {{"squad_size", 1}, {"delay", 1}, {"reward", 1}, {"target", 2}, {"objective", 2}, {"summary", 2}, {"budget", 1}, {"status", 2}};
        for (const auto& [name, type] : types) CHECK(int(info.variableType(name)) == type, std::string(name) + " has a " + (type == 1 ? "number" : "text"));
    }
    {  // More of what the game reads, and of what it does not.
        cmbw::CrigMapInfo info;
        info.variables = {{"n", 1}, {"m", 1}, {"label", 2}, {"either", 3}}, info.variablesKnown = true, info.locations = {"anywhere"};
        const auto problem = [&](const std::string& text) {
            const cmbw::CrigLine l = cmbw::parseCrigLine(text);
            if (!l.command) return std::string("no command");
            for (size_t k = 0; k < l.command->args.size(); ++k)
                if (const std::string p = cmbw::crigValueProblem(l, k, info); !p.empty()) return p;
            return cmbw::crigRestProblem(l, info);
        };
        for (const char* ok : {"var x = ((($n + 1) * 2) - ($m / (3 + 4))) % 5", "var x = -(-$n)", "var x = - 5", "var x = \"\" + 5", "var x = $n / 0.5", "var x = 2147483647",
                               "format x \"{{{}}}\" $n", "format x \"{{literal}}\"", "format x \"{:f} {:.0f} {:}\" $n $n $n", "format x \"{:>10} {:*^8.3s} {:12}\" $label \"a\" $label",
                               "format x \"{0:.2f} {1:<5} {0}\" $n $label", "format x \"{:.1f} {:>4}\" $either $either", "format x \"{:.1f}\" 10%", "format x $label [elapsed_time]",
                               "wait 5s", "wait $n", "wait 1m30s # a note", "print \"a\" - a note", "wait 5s - 2nd wave", "wait 5s - (boss arrives)", "var go! = 1", "print_var go!", "bank_clear save!", "var x = -2147483648", "print \"[elapsed_time]\"", "print [Boss]", "var x = random 1 5", "var x = random $n $m",
                               "kill Anywhere $n $n 2.5 true", "music_volume -1 2", "condition var n >= -5", "condition var n *", "condition var label != \"\"",
                               "bank_link_var b v 50% * ($n + 1)", "wait_until var n >= $m", "condition unit_kills Anywhere 1 * $n >= [unit_kills] / 2"})
            CHECK(problem(ok).empty(), std::string(ok) + ": " + problem(ok));
        for (const char* wrong : {"var x = 5 / 0", "var x = 5 % 0 + 1", "var x = 2147483648", "var x = 9999999999", "var x = random -5 5", "var x = random 1 -5",
                                  "format x \"{:d}\" $n", "format x \"{:.2}\" $n", "format x \"{:>5}\" $n", "format x \"{:5}\" 5", "format x \"{:.1f}\" $label", "format x \"{:.1f}\" \"a\"",
                                  "format x \"{name}\" $n", "format x \"{:{}}\" $label $n", "format x \"{1:.1f}\" $n $label", "format x", "var x", "var x =", "var x=5", "condition var x>=5", "timer t =",
                                  "wait [elapsed_time]", "kill Anywhere 1 men [player_minerals 1] true", "wait $n * 2", "wait 5 + 3", "print \"Wins: \" + $n", "print $label + \"!\"",
                                  "kill Anywhere 1 men $n + 1 true", "print [elapsed_time]", "condition unit_count Anywhere 1 men >= [player_gas 1]", "kill Anywhere 1 men -5 true",
                                  "wait_until var n >= [elapsed_time]", "set_unit_kills Anywhere 1 * 0 +="})
            CHECK(!problem(wrong).empty(), std::string(wrong) + " is marked");
    }
    {  // The parts of a calculation (MOD-140).
        const auto shown = [](const std::string& text, const std::string& kind) {
            std::string s;
            for (const cmbw::CrigPart& p : cmbw::crigParts(text, kind)) s += "<" + text.substr(p.from, p.size) + ">";
            return s;
        };
        CHECK(shown("7.5 + ($level * 2)", "value") == "<7.5><+><(><$level><*><2><)>" && shown("-($n) - -5", "value") == "<-(><$n><)><-><-5>", "operands, operators, parentheses");
        CHECK(shown("([unit_max_energy] - [unit_energy]) / 2", "amount") == "<(><[unit_max_energy]><-><[unit_energy]><)></><2>" && shown("10% * [unit_max_health]", "amount") == "<10%><*><[unit_max_health]>",
              "a unit's values and a percent");
        CHECK(shown("<= 50% * [unit_max_health]", "amountquota") == "<<=><50%><*><[unit_max_health]>" && shown("5", "amountquota") == "<><5>" && shown("*", "amountquota").empty(), "the comparison");
        CHECK(shown("$a (100 * $a / $b) \"x (y\" [player_gas (1 + 1)]", "values") == "<$a><(><100><*><$a></><$b><)><\"x (y\"><[player_gas (1 + 1)]>", "format's values");
        CHECK(shown("random 1 5", "value").empty() && shown("5 +", "value").empty() && shown("(5", "value").empty() && shown("5 6", "value").empty() && shown("", "values").empty() &&
                  shown("5s", "timevalue").empty() && shown("$random_1", "value") == "<$random_1>",
              "no parts: the whole value");
        CHECK(cmbw::crigSetPart("$n-3", "value", 1, "*") == "$n * 3" && cmbw::crigSetPart("10*3", "value", 1, "%") == "10 % 3" && cmbw::crigSetPart("5*3", "value", 0, "$n") == "$n *3",
              "an operator gets its spaces, and a name does not take the * after it");
        CHECK(cmbw::crigSetPart("2 * 3", "value", 2, "$n + 1") == "2 * ($n + 1)" && cmbw::crigSetPart("5", "value", 0, "$n + 1") == "$n + 1" && cmbw::crigSetPart("$a $b", "values", 1, "$b + 1") == "$a ($b + 1)" &&
                  cmbw::crigSetPart("2 * 3", "value", 2, "(1 + 1)") == "2 * (1 + 1)" && cmbw::crigSetPart("2 * 3", "value", 2, "(1 + 1) * (2 + 2)") == "2 * ((1 + 1) * (2 + 2))",
              "a calculation as an operand gets parentheses");
        CHECK(cmbw::crigSetPart("5", "amountquota", 0, "<") == "< 5" && cmbw::crigSetPart(">= 5", "amountquota", 0, "<") == "< 5" && cmbw::crigSetPart(">= 5", "amountquota", 1, "$n + 1") == ">= $n + 1", "another comparison");
        CHECK(cmbw::crigRemovePart("$a+2*$k", "value", 2) == "$a *$k" && cmbw::crigRemovePart("$a ($b)", "values", 2) == "$a" && cmbw::crigRemovePart("-($n)", "values", 1).empty() &&
                  cmbw::crigRemovePart("(($n) + 1) $b", "values", 2) == "1 $b" && !cmbw::crigCanRemovePart("($n)", "value", 1),
              "Remove keeps a space before *, and takes the parentheses of one value");
        CHECK(cmbw::crigRemovePart("1 + 2 * 3", "value", 2) == "1 * 3" && cmbw::crigRemovePart("1 + 2", "value", 0) == "2" && cmbw::crigRemovePart("(1 + 2) * 3", "value", 3) == "1 * 3" &&
                  cmbw::crigRemovePart("$a (1 + 2) $b", "values", 6) == "$a (1 + 2)" && cmbw::crigRemovePart("$a  $b $c", "values", 1) == "$a  $c" && cmbw::crigRemovePart("-(1 + 2)", "value", 3) == "-(1)" &&
                  cmbw::crigRemovePart("5", "value", 0) == "5" && !cmbw::crigCanRemovePart(">= 5", "amountquota", 1),
              "an operand goes with its operator");
        CHECK(cmbw::crigAddPart("$n", "value", "1") == "$n + 1" && cmbw::crigAddPart("$a", "values", "$b * 2") == "$a ($b * 2)" && cmbw::crigAddPart("", "values", "$b") == "$b", "one more operand");
        CHECK(cmbw::crigTypedValue("value", "Mission ready") == "\"Mission ready\"" && cmbw::crigTypedValue("value", " 5 ") == "5" && cmbw::crigTypedValue("value", "$n + 1") == "$n + 1" &&
                  cmbw::crigTypedValue("value", "true") == "true" && cmbw::crigTypedValue("value", "random 1 5") == "random 1 5" && cmbw::crigTypedValue("value", "score + 1") == "score + 1" &&
                  cmbw::crigTypedValue("values", "Ready") == "\"Ready\"" && cmbw::crigTypedValue("text", "Well done") == "\"Well done\"" && cmbw::crigTypedValue("text", "a.wav") == "a.wav" &&
                  cmbw::crigTypedValue("text", "$label") == "$label" && cmbw::crigTypedValue("number", "abc") == "abc",
              "a typed text gets its quotes");
    }
    {  // A set of players or units with spaces is one value; the line writes the same.
        const char* const spaced = "kill Anywhere 1 | 2 men &!5 5 true";
        const cmbw::CrigLine l = cmbw::parseCrigLine(spaced);
        CHECK(l.values.size() == 5 && l.values[1] == "1 | 2" && l.values[2] == "men &!5" && l.values[4] == "true" && cmbw::crigLineText(l) == spaced,
              "1 | 2 is one value");
        const cmbw::CrigLine t = cmbw::parseCrigLine("set_unit_kills Anywhere 1| 2 men 5 |= 3");
        CHECK(t.values.size() == 6 && t.values[1] == "1| 2" && t.values[4] == "|=" && t.values[5] == "3", "|= stays an operator");
        CHECK(cmbw::crigRenameLocation("kill Anywhere 1 | 2 men 5 true\nmove_location Base Base 1 | 2 men 0 0 0 0", "Base", "Gate") ==
                  "kill Anywhere 1 | 2 men 5 true\nmove_location Gate Gate 1 | 2 men 0 0 0 0",
              "a renamed location in a line with such a set");
        const cmbw::CrigLine v = cmbw::parseCrigLine("condition var z === 0");
        CHECK(v.values.size() == 2 && v.values[1] == "=== 0" && v.rest.empty(), "=== is an operator");
    }
    {  // The lines of a Comment as the game reads them.
        const auto marks = [](std::vector<std::string> lines) {
            std::string s;
            for (const std::string& p : cmbw::crigCommentProblems(lines)) s += p.empty() ? '.' : 'x';
            return s;
        };
        CHECK(marks({"Kill all revealers", "a note", "kill Anywhere 1 men 5 true", "# a note", "  # a note"}) == ".....", "notes before a command, and # notes");
        CHECK(marks({"wait 1s", "The Base is safe", "wiat 1s", "Kill all revealers", "condition var x == 1"}) == ".xxx.",
              "after a command: a note without #, a typo, a note that is a command");
        CHECK(marks({"wait 1s", "", "wait 2s", "  # a note"}) == "...x", "an empty line is skipped; spaces before # after a command");
        CHECK(marks({"wait 1s", "-----", "wait 2s", "what"}) == ".x.." && marks({"wait 1s", "-----"}) == "..", "a line with no word ends the comment");
        CHECK(marks({"#lua test", "wait 1s", "x = 1"}) == "...", "a Lua script is not checked");
    }
    {  // The lists to add from (GitHub #389: Add action crashed).
        const auto& all = cmbw::crigCommands();
        std::string wrong;
        size_t listed = 0;
        for (const bool actions : {false, true}) {
            bool local = false;
            for (const size_t i : cmbw::crigAddList(actions)) {
                ++listed;
                if ((all[i].kind == "condition") == actions || (local && all[i].kind != "local_action")) wrong += " " + all[i].names.front();
                local = all[i].kind == "local_action";
            }
        }
        CHECK(listed == all.size() && wrong.empty(), "the lists to add from have each command once, the actions on each player's screen last");
    }
    {  // The help and the first values.
        std::string without;
        for (const cmbw::CrigCommand& c : cmbw::crigCommands())
            if (cmbw::crigHelp(c).empty()) without += " " + c.names.front();
        if (!without.empty()) std::printf("  no help:%s\n", without.c_str());
        CHECK(without.empty(), "each command has a help text");
        CHECK(cmbw::crigDefaultValue("timequota") == "<= 1s" && cmbw::crigDefaultValue("quota") == ">= 1", "a new time condition: within the time");
        cmbw::RecolorValue v;
        CHECK(cmbw::parseRecolorLine("recolor (0.5 $a 1 1 1) (1 1 1 1 $b.c) $d", v) && v.stops.size() == 2 && v.stops[0].r == 0.5f && v.stops[0].g == 1 && v.seconds == 1,
              "a recolor line with variables: each is 1");
    }
}

// Tables of the mod's sizes with some values (its .datex files): no game data.
class TableFiles final : public FileSource {
public:
    std::map<std::string, Bytes> files;
    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        const auto it = files.find(name);
        if (it == files.end()) return error = "no " + name, false;
        return out = it->second, true;
    }
    bool hasFile(const std::string& name, uint64_t*) const override { return files.count(name) > 0; }
    std::vector<std::string> listFiles() const override { return {}; }
};

// The Data workspace's changes on a Cosmonarchy map (mods/cmbw_table_edit.h).
void tableEditChecks() {
    auto files = std::make_unique<TableFiles>();
    files->files["arr\\units.datex"].assign(3000 * 99, 0);  // (99 bytes for each unit, 42 for each weapon, 15 for each flingy)
    files->files["arr\\weapons.datex"].assign(1000 * 42, 0);
    files->files["arr\\flingy.datex"].assign(1000 * 15, 0);
    files->files["arr\\sprites.datex"].assign(2000 * 7, 0);
    Bytes& u = files->files["arr\\units.datex"];
    // (the arrays before Hit Points have 2+2+2+2+4+1+1+2 bytes: units 5 and 2000 have 40 hit points, unit 5 has 20 shields)
    for (const int e : {5, 2000}) u[size_t(16 * 3000 + e * 4 + 1)] = 40;
    u[size_t(13 * 3000 + 5)] = 1, u[size_t(14 * 3000 + 5 * 2)] = 20;
    GameData data;
    data.open(std::move(files), nullptr);
    std::string err;
    {  // The mod's texts: an entry on each line, <N> is a byte.
        const std::string lines = "<0>\r\nGauss Rifle<0>\r\ne<0><4>Tank Mode <1>(<3>E<1>)<0>\r\n<a> 1 < 2<300><0>";
        StatTxt s;
        s.loadLines(Bytes(lines.begin(), lines.end()));
        CHECK(s.count() == 4 && s.stock(0).empty() && s.stock(1) == "Gauss Rifle" && s.rest(1).empty() &&
                  s.stock(2) == std::string("e\0\4Tank Mode \1(\3E\1)", 19) && s.stock(3) == "<a> 1 < 2<300>",
              "the mod's text file");
    }
    cmbw::TableEdits t;
    const bool loaded = cmbw::loadTableEdits(data, nullptr, t, err);
    if (!loaded) std::printf("  %s\n", err.c_str());
    CHECK(loaded && t.units.schema().entries == 3000 && t.weapons.schema().entries == 1000 && t.flingy.schema().entries == 1000, "the tables have the mod's entries");
    if (!loaded) return;
    CHECK(t.units.value(*t.units.field("Hit Points"), 5) == 40 * 256 && t.units.value(*t.units.field("Hit Points"), 2000) == 40 * 256 &&
              t.units.value(*t.units.field("Shield Amount"), 5) == 20 && t.units.value(*t.units.field("Shield Enable"), 5) == 1,
          "the values are at the mod's places");
    CHECK(!t.units.field("Graphics") && !t.units.field("Armor Upgrade") && !t.weapons.field("Weapon Type") && t.weapons.field("Graphics"), "only the values that table_edit has");
    CHECK(cmbw::tableEditsText(t).empty(), "no changes: no text");
    const auto set = [](DatTable& table, const char* field, int e, uint32_t v) { table.set(*table.field(field), e, v); };
    set(t.units, "Hit Points", 5, 60 * 256), set(t.units, "Hit Points", 2000, 60 * 256);
    set(t.units, "Shield Amount", 5, 10), set(t.units, "Shield Enable", 7, 1), set(t.units, "Shield Amount", 7, 50);
    set(t.units, "Ground Weapon", 5, 700), set(t.units, "Portrait", 5, 0xFFFF);
    set(t.units, "Special Ability Flags", 5, 1u << 2 | 1u << 28), set(t.units, "Unit Size Right", 5, 12), set(t.units, "StarEdit Placement Box Width", 5, 64);
    set(t.weapons, "Damage Amount", 700, 25), set(t.weapons, "Target Flags", 700, 3), set(t.flingy, "Speed", 900, 1000);
    set(t.units, "Sprite", 5, 321), set(t.units, "Sprite", 2000, 321), set(t.flingy, "Sprite", 900, 40);
    t.names[524] = "\x04New \\ unit", t.names[5] = "A";
    const std::string text = cmbw::tableEditsText(t);
    const auto has = [&](const char* line) { return ("\r\n" + text + "\r\n").find("\r\n" + std::string(line) + "\r\n") != std::string::npos; };
    std::printf("%s\n", text.c_str());
    CHECK(text.rfind(cmbw::kTableEditsMark, 0) == 0 && has("table_edit unit 5|2000 health 15360"), "one line for the units with the same value");
    CHECK(has("table_edit unit 7 shields_enabled true") && has("table_edit unit 5 ground_weapon 700") && has("table_edit unit 5 portrait_id 65535"), "true or false, a weapon, a value of -1");
    CHECK(has("table_edit unit 5 base_property |= Flyer|Attack") && has("table_edit unit 5 unit_bounds 0 0 12 0") && has("table_edit unit 5 building_dimensions 64 0"),
          "flags by their names, a box with all of its numbers");
    CHECK(has("table_edit weapon 700 damage 25") && has("table_edit weapon 700 target_flags 3") && has("table_edit flingy 900 top_speed 1000"), "weapons and flingy");
    CHECK(has("set_unit_vital_stat (0 0 8192 8192) * 5|2000 65535 hitpoints *= 1.5") && has("set_unit_vital_stat (0 0 8192 8192) * 5 65535 shields *= 0.5") &&
              has("set_unit_vital_stat (0 0 8192 8192) * 7 65535 shields = 65535"),
          "the units on the map get their share of the new maximum");
    CHECK(has("unit_sprite * 5|2000 sprite_id 321") && text.find("unit_sprite") < text.find("exit_if") && has("table_edit flingy 900 sprite_id 40"),
          "a unit's sprite has its own command, before the lines that run once");
    CHECK(has("set_player_unit_name * 524 \"\x04New \\ unit\"") && text.find("set_player_unit_name") < text.find("exit_if"), "a unit's name has its own command");
    CHECK(cmbw::unitNameEdits(text) == t.names && cmbw::unitNameEdits("set_player_unit_name 1 5 \"A\"\r\nset_player_unit_name * 5 A\r\nset_player_unit_name * 5 \"\"\r\nset_player_unit_name * 5 \"A\" \"").empty(),
          "the names, and other name lines are not values");
    CHECK(cmbw::unitNameText("The \"Big\"\r\none") == "The 'Big'  one" && cmbw::unitNameText(" \x04 ").empty(), "a typed name as the line can have it");
    const cmbw::UnitSpriteEdits sprites = cmbw::unitSpriteEdits(text);
    CHECK((sprites.units == std::map<uint16_t, uint16_t>{{5, 321}, {2000, 321}}) && sprites.flingy == std::set<int>{900}, "the sprites that the map view shows");
    CHECK(cmbw::unitSpriteEdits("unit_sprite 1 5 sprite_id 3\r\nunit_sprite * 5 unit_id 3").units.empty(), "other sprite lines are not values");
    {  // Each line is one that the mod's commands have, with good values.
        std::vector<std::string> lines;
        for (size_t at = 0; at < text.size();) {
            const size_t end = std::min(text.find("\r\n", at), text.size());
            lines.push_back(text.substr(at, end - at)), at = end + 2;
        }
        std::string wrong;
        cmbw::CrigMapInfo info;
        info.unitTypes = 3000, info.variables = {{"stardraft_data", 1}}, info.variablesKnown = true;
        const auto problems = cmbw::crigCommentProblems(lines);
        for (size_t i = 0; i < lines.size(); ++i) {
            const cmbw::CrigLine l = cmbw::parseCrigLine(lines[i]);
            if (!problems[i].empty() || (i && !l.command)) wrong += "\n  " + lines[i];
            for (size_t k = 0; k < l.values.size(); ++k)
                if (const std::string p = cmbw::crigValueProblem(l, k, info); !p.empty()) wrong += "\n  " + lines[i] + ": " + p;
            if (const std::string p = cmbw::crigRestProblem(l, info); !p.empty()) wrong += "\n  " + lines[i] + ": " + p;
        }
        if (!wrong.empty()) std::printf("  wrong:%s\n", wrong.c_str());
        CHECK(wrong.empty(), "the editor's own check of the lines finds nothing");
    }
    cmbw::TableEdits again;
    cmbw::loadTableEdits(data, nullptr, again, err);
    cmbw::readTableEditsText(text, again);
    CHECK(again.units.bytes() == t.units.bytes() && again.weapons.bytes() == t.weapons.bytes() && again.flingy.bytes() == t.flingy.bytes() && again.other.empty(),
          "the text read again gives the same values");
    CHECK(cmbw::tableEditsText(again) == text, "and the same text");
    cmbw::readTableEditsText(text + "\r\ntable_edit unit 5 health += 256\r\ntable_edit unit 9000 armor 1\r\nwait 1s", again);
    CHECK(again.other.size() == 3 && cmbw::tableEditsText(again).find("health += 256\r\ntable_edit unit 9000 armor 1\r\nwait 1s\r\nexit_if") != std::string::npos,
          "lines that StarDraft did not write stay");
    set(t.units, "Special Ability Flags", 5, 0);
    CHECK(!t.units.changed(*t.units.field("Special Ability Flags"), 5), "flags set back are no change");
    CHECK(t.units.badValue(*t.units.field("Sight Range"), 5, 21) && !t.units.badValue(*t.units.field("Sight Range"), 5, 12) &&
              t.units.badValue(*t.units.field("Hit Points"), 5, 0x80000000u) && t.units.badValue(*t.units.field("Ground Weapon"), 5, 1000) &&
              !t.units.badValue(*t.units.field("Ground Weapon"), 5, 130) && t.flingy.badValue(*t.flingy.field("Sprite"), 5, 2000) &&
              !t.weapons.badValue(*t.weapons.field("Explosion Type"), 5, 30),
          "the mod's limits, not the game's");
    {  // The map's own unit settings (Map data) are what a change starts from.
        UnitSettings map;
        map.units[5].useDefault = false, map.units[5].hitPoints = 80 * 256;
        cmbw::TableEdits m;
        cmbw::loadTableEdits(data, &map, m, err);
        const DatField& hp = *m.units.field("Hit Points");
        CHECK(m.units.value(hp, 5) == 80 * 256 && !m.units.changed(hp, 5), "the map's hit points are not a change");
        m.units.set(hp, 5, 40 * 256);
        CHECK(cmbw::tableEditsText(m).find("5 65535 hitpoints *= 0.5") != std::string::npos, "the share is of the map's hit points");
    }
}

// The trigger in a map: added, changed and taken out, each one undo step.
void tableEditTriggerChecks(Editor& ed) {
    const size_t triggers = ed.classicTriggers().triggers.size(), steps = ed.undoSteps();
    const std::string one = std::string(cmbw::kTableEditsMark) + "\r\ntable_edit unit 5 armor 1", two = one + "\r\ntable_edit unit 6 armor 2";
    CHECK(cmbw::mapTableEdits(ed).empty() && !cmbw::setMapTableEdits(ed, ""), "a map with no changes");
    CHECK(cmbw::setMapTableEdits(ed, one) && cmbw::mapTableEdits(ed) == one && ed.undoSteps() == steps + 1, "the changes are in the map, in one step");
    const ClassicTriggers t = ed.classicTriggers();
    CHECK(t.triggers.size() == triggers + 1 && t.triggers[0].players[17] && t.triggers[0].actionCount() == 1 && t.triggers[0].actions[0].type == 47 &&
              t.triggers[0].conditions[0].type == 22 && !(t.triggers[0].flags & 4),
          "one trigger, first in the list, for all players");
    const size_t strings = ed.strings().size();
    CHECK(cmbw::setMapTableEdits(ed, two) && cmbw::mapTableEdits(ed) == two && ed.classicTriggers().triggers.size() == triggers + 1 && ed.strings().size() == strings,
          "a new change goes into the same trigger and string");
    ed.undo();
    CHECK(cmbw::mapTableEdits(ed) == one, "undo");
    ed.redo();
    CHECK(cmbw::setMapTableEdits(ed, "") && cmbw::mapTableEdits(ed).empty() && ed.classicTriggers().triggers.size() == triggers, "no changes: no trigger");
    ed.undo(3);
    CHECK(ed.classicTriggers().triggers.size() == triggers && cmbw::mapTableEdits(ed).empty(), "all undone");
}

// The command lines of the maps in a folder that the editor marks, each once (to compare with what the game reads).
int crigMapMarks(const fs::path& folder) {
    std::set<std::string> seen;
    int maps = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::string ext = it->path().extension().string(), e;
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        Bytes raw;
        if ((ext != ".scx" && ext != ".scm") || !readMapChk(it->path(), raw, e)) continue;
        const Chk chk = Chk::parse(raw);
        ++maps;
        for (const std::string& p : cmbw::crigValueProblems(chk, cmbw::crigMapInfo(chk, 3000)))
            if (seen.insert(p.substr(std::min(p.find('"'), p.size()))).second) std::printf("%s: %s\n", it->path().filename().string().c_str(), p.c_str());
    }
    return std::printf("%d maps, %zu lines marked\n", maps, seen.size()), 0;
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--crigs") return crigMapMarks(argv[2]);
    crigChecks();
    tableEditChecks();
    if (argc == 2 && std::string(argv[1]) == "--crigs") return std::printf("%d failures\n", failures), failures ? 1 : 0;
    if (argc < 4) return std::fprintf(stderr, "usage: cmbw_test <Cosmonarchy install> <Cosmonarchy map> <scratch dir> [Remastered install]\n"), 2;
    std::string err;
    GameData data;
    if (!cmbw::open(data, argv[1], err)) return std::fprintf(stderr, "cannot open the Cosmonarchy data: %s\n", err.c_str()), 1;
    {  // The mapper's fill (MOD-109): each repeat length that a matched rect shows, for a tile of another tile group.
        Tileset t;
        t.megatiles.resize(2);
        t.groups.resize(8);
        for (size_t g = 1; g < t.groups.size(); ++g) t.groups[g].megatiles.fill(1);
        int tried = 0, wrong = 0;
        // (a rect matched at these subtiles of one tile group: the variants that the fill takes in another one)
        auto filled = [&](const std::vector<int>& matched, const std::vector<int>& want) {
            std::vector<tilejoin::Pair> known, pairs;
            for (int k : matched) known.push_back({uint16_t(32 + k), uint16_t(33 + k)});
            for (int k : want) pairs.push_back({uint16_t(64 + k), uint16_t(65 + k)});
            const uint16_t v = pairs[0][0];
            const bool ok = tilejoin::variantsAt(t, v, 0, tilejoin::layoutAt(t, v, 0, {{1, known}})) == pairs;
            if (!ok) std::printf("  matched from subtile %d, %zu variants: wrong at %d\n", matched[0], matched.size(), want[0]);
            ++tried, wrong += !ok;
        };
        for (int period = 2; period <= 8; period += 2)
            for (int n = 2; n * period <= 16; ++n) {
                std::vector<int> subs;
                for (int k = 0; k < n; ++k) subs.push_back(k * period);
                filled(subs, subs);
            }
        // (a last block cut off, a start in the middle, steps that are not even; then another rect beside the matched one)
        for (const std::vector<int>& s : {std::vector<int>{0, 6, 12}, {2, 8, 14}, {0, 10}, {4, 6, 8, 10}, {2, 4}, {0, 2, 8}, {1, 3, 5}}) filled(s, s);
        filled({0, 6, 12}, {2, 8, 14}), filled({0, 4}, {10, 14}), filled({0, 2, 4, 6}, {8, 10, 12, 14}), filled({4, 6, 8, 10}, {12, 14}), filled({0, 10}, {4, 14});
        // (two rects matched, a third beside them: never their tiles; a rect with one picture for all its variants)
        auto third = [&](const std::vector<int>& a, const std::vector<int>& b, const std::vector<int>& want) {
            tilejoin::Known known;
            for (int k : a) known[1].push_back({uint16_t(32 + k), uint16_t(33 + k)});
            for (int k : b) known[2].push_back({uint16_t(32 + k), uint16_t(33 + k)});
            std::vector<tilejoin::Pair> pairs;
            for (int k : want) pairs.push_back({uint16_t(32 + k), uint16_t(33 + k)});
            const uint16_t v = pairs[0][0];
            const bool ok = tilejoin::variantsAt(t, v, 0, tilejoin::layoutAt(t, v, 0, known, {3})) == pairs;
            if (!ok) std::printf("  two rects from %d and %d: wrong at %d\n", a[0], b[0], want[0]);
            ++tried, wrong += !ok;
        };
        third({0, 2, 4, 6}, {8, 12}, {10, 14}), third({0, 6}, {2, 4}, {8}), third({0, 0, 0}, {4, 4}, {2});
        CHECK(tried == 27 && !wrong, "the fill takes the repeat length of the terrain's matched rects, not a usual one");
    }
    {  // The program's ISOM terrains: the mod author's terrain rules (cmbw_mapper_rules.inc), with no override.
        Tileset t;
        CHECK(t.load(data, 0, err) && !t.modTerrains.empty(), "the mod author's terrain rules give the Badlands its mod terrains");
    }
    {  // Fill reads tiles placed by hand (TER-26): a mod terrain's tiles copied onto its ground (the ISOM stays the ground's)
        // count as that terrain. A fill on them fills the patch only; a fill round them leaves them as it leaves the same
        // patch painted with the brush (a terrain whose border with the fill's is wide can be all border then).
        int tried = 0, onPatch = 0, round = 0;
        Tileset ts;
        ts.load(data, 0, err);
        for (const Tileset::ModTerrain& mt : ts.modTerrains) {
            if (tried >= 6 || mt.foreign() || mt.variantOf || mt.groundTemplate || mt.ground >= Tileset::kModTerrainIds || !mt.fill) continue;
            uint16_t other = 0;  // (a game terrain that a fill can put on the ground)
            for (uint16_t y = 1; y < 24 && !other; ++y) {
                Editor plain(data);
                if (y != mt.ground && plain.newMap(64, 64, 0, mt.ground, err) && plain.fillTerrain(200, 200, y) && plain.terrainAt(200, 200) == y) other = y;
            }
            if (!other) continue;
            Editor painted(data), a(data), c(data);
            if (!painted.newMap(64, 64, 0, mt.ground, err) || !a.newMap(64, 64, 0, mt.ground, err) || !c.newMap(64, 64, 0, mt.ground, err)) continue;
            painted.paintBrush(1024, 1024, mt.id, Brush{Brush::Diamond, 5.0f});
            if (painted.terrainAt(1024, 1024) != mt.id) continue;
            ++tried;
            for (Editor* e : {&a, &c})
                e->editTerrainSections([&](Chk& k) {
                    if (const Section* s = painted.chk().find("TILE")) k.set("TILE", Bytes(s->data));
                    if (const Section* s = painted.chk().find("MTXM")) k.set("MTXM", Bytes(s->data));
                });
            if (a.terrainAt(1024, 1024) != mt.ground) continue;  // (the ISOM under the copied tiles is the ground's)
            a.fillTerrain(1024, 1024, other);
            const bool okPatch = a.terrainAt(1024, 1024) == other && a.terrainAt(200, 200) == mt.ground;
            c.fillTerrain(200, 200, other);
            painted.fillTerrain(200, 200, other);
            const bool okRound = c.terrainAt(200, 200) == other && c.terrainAt(1024, 1024) == painted.terrainAt(1024, 1024);
            onPatch += okPatch, round += okRound;
            if (!okPatch || !okRound)
                std::printf("      %s on %u, filled with %u: on the patch %u (far %u), round it %u (painted %u)\n", mt.name.c_str(), unsigned(mt.ground),
                            unsigned(other), unsigned(a.terrainAt(1024, 1024)), unsigned(a.terrainAt(200, 200)), unsigned(c.terrainAt(1024, 1024)),
                            unsigned(painted.terrainAt(1024, 1024)));
        }
        std::printf("      hand-placed mod terrains: %d tried, fill on the patch %d, fill round it %d\n", tried, onPatch, round);
        CHECK(tried > 0 && onPatch == tried, "Fill on a mod terrain's hand-placed tiles fills the patch only (TER-26)");
        CHECK(tried > 0 && round == tried, "Fill round a mod terrain's hand-placed tiles leaves them as painted ones (TER-26)");
    }
    {  // A game terrain's tiles placed by hand on a mod's map, below a mod terrain painted with the brush: they count as
        // the game's terrain (TER-26). A fill on them fills them only, not the ground round them.
        Tileset ts;
        ts.load(data, 0, err);
        const Tileset::ModTerrain* mt = nullptr;
        for (const Tileset::ModTerrain& m : ts.modTerrains)
            if (!mt && !m.foreign() && !m.variantOf && !m.groundTemplate && m.ground < Tileset::kModTerrainIds && m.fill) mt = &m;
        std::vector<uint16_t> others;  // (game terrains that a fill can put on the ground)
        for (uint16_t y = 1; mt && y < 24 && others.size() < 2; ++y) {
            Editor plain(data);
            if (y != mt->ground && plain.newMap(64, 64, 0, mt->ground, err) && plain.fillTerrain(200, 200, y) && plain.terrainAt(200, 200) == y) others.push_back(y);
        }
        bool ok = false;
        if (mt && others.size() == 2) {
            Editor tiles(data), e(data);
            tiles.newMap(64, 64, 0, mt->ground, err), e.newMap(64, 64, 0, mt->ground, err);
            for (Editor* x : {&tiles, &e}) x->paintBrush(1024, 640, mt->id, Brush{Brush::Diamond, 3.0f});
            tiles.paintBrush(1024, 1240, others[0], Brush{Brush::Diamond, 3.0f});
            e.editTerrainSections([&](Chk& k) {
                if (const Section* s = tiles.chk().find("TILE")) k.set("TILE", Bytes(s->data));
                if (const Section* s = tiles.chk().find("MTXM")) k.set("MTXM", Bytes(s->data));
            });
            e.fillTerrain(1024, 1240, others[1]);
            ok = e.terrainAt(1024, 1240) == others[1] && e.terrainAt(200, 200) == mt->ground && e.terrainAt(1024, 640) == mt->id;
            std::printf("      %s painted, %u placed by hand, filled with %u: the patch %u, far %u, the mod terrain %u\n", mt->name.c_str(), unsigned(others[0]),
                        unsigned(others[1]), unsigned(e.terrainAt(1024, 1240)), unsigned(e.terrainAt(200, 200)), unsigned(e.terrainAt(1024, 640)));
        }
        CHECK(ok, "Fill on a game terrain's hand-placed tiles on a mod's map fills them only (TER-26)");
    }
    {  // A terrain with another tileset's template (Desert's Asphalt (Dirt)) beside Tar (Dirt): the Dirt between them has
        // room for both edges (MOD-138). No rect has a corner of each, no rect of the Tar's shore is flat Dirt, and the rects of
        // only Dirt have Dirt's tiles. (A shore rect with one or two Tar corners can be flat in the game too.)
        Editor both(data);
        CHECK(both.newMap(64, 64, 5, 1, err), "a new Desert map for the shore check");
        uint16_t asphalt = 0;
        for (const auto& m : both.tileset().modTerrains)
            if (m.name == "Asphalt (Dirt)" && m.foreign()) asphalt = m.id;
        CHECK(asphalt != 0, "the rules have Desert's Asphalt (Dirt), from another tileset's template");
        const int solid = solidTileGroup(both.tileset(), 1);
        int rects = 0, mixed = 0, flat = 0, wrong = 0;
        for (int gap = 4; gap <= 9 && asphalt; ++gap) {
            both.paintBrush(1024, 1024, 1, Brush{Brush::Diamond, 64.0f}), both.paintBrush(800, 1024, 3, Brush{Brush::Diamond, 3.0f});
            both.paintBrush(800 + gap * 64, 1024, asphalt, Brush{Brush::Diamond, 3.0f});
            const IsomGrid& g = both.isomGrid();
            const TerrainLayer t = readTerrain(both.chk(), "TILE");
            for (int ry = 0; ry < 64; ++ry)
                for (int rx = 0; rx < 32; ++rx) {
                    const int par = (rx + ry) & 1, ay = par ? ry + 1 : ry, by = par ? ry : ry + 1;
                    int tar = 0, dirt = 0, all = 0;
                    for (const auto& [x, y] : std::initializer_list<std::pair<int, int>>{{rx - 1, ay}, {rx, ay - 1}, {rx, ay + 1}, {rx + 1, ay}, {rx, by}, {rx + 1, by - 1}, {rx + 1, by + 1}, {rx + 2, by}})
                        if (const uint16_t c = g.terrainAt(x, y)) ++all, tar += c == 3, dirt += c == 1;
                    const int group = t.tiles[size_t(ry) * 64 + size_t(rx) * 2] >> 4;
                    const bool isDirt = group == solid || group == solid + 1;
                    mixed += tar && tar + dirt < all;
                    if (tar > 2 && dirt) ++rects, flat += isDirt;
                    if (dirt == all) wrong += !isDirt;
                }
        }
        std::printf("      %d shore rects beside Asphalt, %d flat, %d with Asphalt too, %d Dirt rects with other tiles\n", rects, flat, mixed, wrong);
        CHECK(rects > 0 && !mixed && !flat && !wrong, "Asphalt (Dirt) beside a Tar shore: both edges are whole, Dirt is Dirt");
    }
    {  // Ash World's High Dirt on Dirt: its template has the 8 rects of a cliff right beside Magma, as Badlands' has them for
        // Water (MOD-139). With no tiles for them a cliff keeps Dirt between it and Magma, with tiles it uses them.
        Editor ed(data);
        CHECK(ed.newMap(64, 64, 3, 2, err), "a new Ash World map for the cliff beside Magma");
        const size_t ash = terrainrules::templateRects(ed.tileset(), 2, 5).size();
        Tileset bad;
        CHECK(bad.load(data, 0, err) && ash == 44 && terrainrules::templateRects(bad, 1, 2).size() == ash, "Ash World's High Dirt has as many rects as Badlands' (44)");
        const std::vector<Tileset::ModTerrain> rules = ed.tileset().modTerrains;
        uint16_t cliff = 0;
        for (const auto& m : rules)
            if (m.name == "High Crushed Cliff (Dirt)" && !m.variantOf) {
                cliff = m.id;
                CHECK((terrainrules::completeness(ed.tileset(), m) == std::pair<int, int>(36, 36)), "a cliff with no tiles beside Magma is complete");
            }
        CHECK(cliff != 0, "the rules have Ash World's High Crushed Cliff (Dirt)");
        std::set<uint16_t> beside;  // (the 8 rects' groups)
        for (const auto& r : terrainrules::templateRects(ed.tileset(), 2, 5))
            if (groupTerrainsAlways(ed.tileset(), r.group).size() == 3) beside.insert(r.group);
        CHECK(beside.size() == 8, "8 of them are for a cliff beside Magma");
        for (int filled = 0; filled < 2 && cliff; ++filled) {
            std::vector<Tileset::ModTerrain> now = rules;
            std::set<uint16_t> tiles;
            uint16_t next = 1500 * 16;
            for (auto& m : now)
                if (m.id == cliff && filled) {
                    std::vector<TerrainPiece> own;
                    for (uint16_t g : beside) {
                        while (ed.tileset().megatileFor(next) <= 0 || ed.tileset().megatileFor(uint16_t(next + 16)) <= 0) ++next;
                        own.push_back({g, next, uint16_t(next + 16)}), tiles.insert(next), ++next;
                    }
                    std::erase_if(m.pieces, [&](const TerrainPiece& p) { return beside.count(p[0]) != 0; });
                    m.gapPieces = 0, m.pieces.insert(m.pieces.begin(), own.begin(), own.end()), m.setPieces += own.size();
                }
            ed.useModTerrains(now);
            int black = 0, used = 0;
            for (int gap = 3; gap <= 9; ++gap) {
                ed.paintBrush(1024, 1024, 2, Brush{Brush::Diamond, 64.0f}), ed.paintBrush(1024, 1024 + gap * 32, 1, Brush{Brush::Diamond, 3.0f});
                ed.paintBrush(1024, 1024 - gap * 32 + (gap & 1) * 32, cliff, Brush{Brush::Diamond, 4.0f});
                for (uint16_t v : readTerrain(ed.chk(), "TILE").tiles) black += v <= 1, used += tiles.count(v) != 0;
            }
            std::printf("      a cliff beside Magma, %s: %d black tiles, %d of its tiles for it\n", filled ? "8 rects filled" : "no tiles for it", black, used);
            CHECK(!black && (used > 0) == (filled != 0), filled ? "a cliff beside Magma uses its tiles" : "a cliff with no tiles beside Magma leaves nothing black");
        }
    }
    {  // The recolor CRIG (src/mods/cmbw_recolor.cpp): its line both ways and the plugin's math (no map needed).
        cmbw::RecolorValue v;
        CHECK(cmbw::parseRecolorLine("recolor (1 0.8 0.8 1 0.5 ) +2s", v) && v.seconds == 2 &&
                  cmbw::parseRecolorLine("recolor (1 1 1 1 1) 2sec", v) && v.seconds == 0 && cmbw::parseRecolorLine("recolor (1 1 1 1 1) 1.2.3s", v) && v.seconds == 0,
              "recolor lines as the plugin reads them: a space before ); a time it cannot read is 0");
        CHECK(cmbw::parseRecolorLine("Recolor (0.6, 0.7, 1.2, 1, 0.4) (1.3 1 0.7 1.1 1) 1.5s", v) && v.command == "recolor" && v.stops.size() == 2 &&
                  v.stops[0].b == 1.2f && v.stops[1].gamma == 1.1f && v.seconds == 1.5 &&
                  cmbw::recolorLineText(v) == "recolor (0.6 0.7 1.2 1 0.4) (1.3 1 0.7 1.1 1) 1.5s",
              "a recolor line: commas skipped, any case; written back with 1.5s");
        CHECK(cmbw::parseRecolorLine("recolor_loop_add (1 1 1 1 1) 2", v) && v.command == "recolor_loop_add" && v.seconds == 2 &&
                  cmbw::parseRecolorLine("recolor (1 1 1 1 1) 12t", v) && v.seconds == 0.5 && cmbw::parseRecolorLine("recolor (1 1 1 1 1) 1.2", v) && v.seconds == 2 &&
                  !cmbw::parseRecolorLine("recolor (1 1 1 1)", v) && !cmbw::parseRecolorLine("recolor 2", v) && !cmbw::parseRecolorLine("kill Anywhere", v),
              "recolor times: ticks, a plain number rounded up; a stop needs 5 numbers (as the plugin, the next word is one)");
        auto rgb = [](std::vector<cmbw::Recolor> s, uint8_t r, uint8_t g, uint8_t b) {
            cmbw::recolorRgb(s, r, g, b);
            return std::array<int, 3>{r, g, b};
        };
        CHECK((rgb({{1, 1, 1, 1, 0}}, 200, 100, 50) == std::array<int, 3>{116, 116, 116}), "recolor: saturation 0 gives the color's brightness");
        CHECK((rgb({{0.5f, 0.5f, 0.5f, 1, 1}}, 101, 101, 101) == std::array<int, 3>{50, 50, 50} &&
                  rgb({{1, 1, 1, 0.5f, 1}}, 101, 101, 101) == std::array<int, 3>{50, 50, 50}),
              "recolor: a factor and the gamma multiply, the fraction cut off");
        const auto dark = rgb({{0, 0, 0, 1, 1}, {1, 1, 1, 1, 1}}, 10, 10, 10), bright = rgb({{0, 0, 0, 1, 1}, {1, 1, 1, 1, 1}}, 250, 250, 250);
        CHECK(dark[0] <= 1 && bright[0] >= 248, "recolor: two stops are a gradient from the darkest colors to the brightest");
    }
    // The learned terrains: badlands group 1665 is High Dirt (5) and its border with 8 (src/mods/cmbw_isom.inc).
    Tileset badlands;
    CHECK(badlands.load(data, 0, err), "the mod's badlands tileset loads");
    {
        // A picture (a gradient with a red square) as an 8-bit PCX of 640 x 480: it reads back at that size, near its colors.
        const int w = 320, h = 200;
        std::vector<uint8_t> rgba(size_t(w) * h * 4, 255);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t* p = &rgba[(size_t(y) * w + x) * 4];
                const bool red = x > 100 && x < 160 && y > 60 && y < 120;
                p[0] = red ? 220 : uint8_t(x * 255 / w), p[1] = red ? 20 : uint8_t(y * 255 / h), p[2] = red ? 20 : 128;
            }
        const auto pcx = cmbw::encodePcx8(rgba, w, h);
        int bw = 0, bh = 0;
        std::vector<uint8_t> back;
        const bool read = cmbw::decodePcxRgba(pcx, bw, bh, back);
        double err2 = 0;
        constexpr int W = 1920, H = 1080;  // (an establishing shot's: the game's screen)
        if (read && bw == W && bh == H)
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x)
                    for (int k = 0; k < 3; ++k)
                        err2 += std::abs(int(back[(size_t(y) * W + x) * 4 + k]) - int(rgba[(size_t(y * h / H) * w + x * w / W) * 4 + k]));
        const double mean = err2 / (double(W) * H * 3);
        std::printf("      PCX from a picture: %zu bytes, %d x %d, mean color error %.1f\n", pcx.size(), bw, bh, mean);
        CHECK(read && bw == W && bh == H && mean < 6, "a picture becomes an 8-bit PCX of 1920 x 1080 near its colors");
        // The text of an establishing shot (MOD-105): the made font has the picture's nearest colors to the game's.
        Bytes gameFont;
        CHECK(data.readFile("game\\tfontgam.pcx", gameFont, err), "the mod has its text colors (tfontgam.pcx)");
        const auto font = cmbw::establishingShotFont(pcx, gameFont);
        std::vector<uint8_t> indexes;
        std::array<uint8_t, 768> palette;
        CHECK(cmbw::decodePcx8(font, bw, bh, indexes, palette) && bw == 192 && bh == 1 &&
                  std::none_of(indexes.begin(), indexes.end(), [](uint8_t i) { return i == 0 || i == 255; }),
              "an establishing shot's font is 192 x 1 (the game reads 192 bytes), without the indexes 0 and 255");
        std::array<int, 32> without{}, with{}, real{};
        CHECK(cmbw::establishingShotTextColors(pcx, gameFont, without) && cmbw::establishingShotTextColors(pcx, font, with) &&
                  cmbw::establishingShotTextColors(gameFont, gameFont, real),
              "the text colors on a picture are known");
        auto off = [&](const std::array<int, 32>& a) {
            int sum = 0;
            for (int c = 1; c < 32; ++c)
                if (real[size_t(c)] >= 0)
                    for (int k : {0, 8, 16}) sum += std::abs((a[size_t(c)] >> k & 255) - (real[size_t(c)] >> k & 255));
            return sum;
        };
        std::printf("      text colors on a picture: %d off with the game's font, %d with the picture's\n", off(without), off(with));
        CHECK(real[4] == 0xFFFFFF && real[0x1F] == (0 << 16 | 228 << 8 | 252) && real[0x0A] == -1, "the game's own text colors (white, turquoise)");
        const int red = with[8];
        CHECK(off(with) * 3 < off(without) * 2 && (red >> 16) > 180 && (red >> 8 & 255) < 80 && (red & 255) < 80,
              "with the made font the text colors are nearer to the game's, and red text is the picture's red");
        CHECK(cmbw::establishingShotFont({}, gameFont).empty(), "no font without a picture");
        CHECK(cmbw::isEstablishingShotFont(font) && !cmbw::isEstablishingShotFont(gameFont) && !cmbw::isEstablishingShotFont(pcx) && !cmbw::isEstablishingShotFont({}),
              "a made font is known by its mark, another picture is not one");
    }
    CHECK(badlands.groupTerrains.size() > 500, "the mod's badlands has the learned terrains of its new groups");
    const auto terrains = tileGroupTerrains(badlands);
    CHECK(terrains.size() > 1665 && terrains[1665][0] == 5 && terrains[1665][1] == 8, "badlands group 1665: High Dirt and its border with 8");
    if (argc > 4) {
        GameData classic;
        Tileset standard;
        CHECK(classic.open(argv[4], err) && standard.load(classic, 0, err) && standard.groupTerrains.empty(),
              "a standard badlands tileset has no learned terrains");
    }

    // The brush: on a Cosmonarchy map, plain terrain painted with it gets some of the mod's tiles of that terrain.
    Editor ed(data);
    CHECK(ed.open(argv[2], err), "the Cosmonarchy map opens");
    tableEditTriggerChecks(ed);
    {
        // The mining simulation's units: each unit as the game's unit of its role in the mod.
        auto unitRow = [](uint16_t type, uint8_t owner) {
            std::vector<uint8_t> u(36, 0);
            u[8] = uint8_t(type), u[9] = uint8_t(type >> 8), u[16] = owner;
            return u;
        };
        std::vector<uint8_t> in;
        const std::pair<uint16_t, uint8_t> rows[] = {{20, 0}, {439, 0}, {41, 1}, {429, 0}, {131, 1}, {221, 11}, {514, 11}, {457, 0}, {149, 1}, {214, 0}};
        for (auto [t, o] : rows) {
            const auto r = unitRow(t, o);
            in.insert(in.end(), r.begin(), r.end());
        }
        uint16_t other = 0;  // (a unit of the mod's own that is no worker, depot or resource)
        for (uint16_t t = 228; t < ed.unitTypes().size() && !other; ++t)
            if (!ed.unitTypes()[t].is(UnitFlag::Worker) && !ed.unitTypes()[t].is(UnitFlag::ResourceDepot) && !ed.unitTypes()[t].is(UnitFlag::ResourceContainer))
                other = t;
        const auto r = unitRow(other, 0);
        in.insert(in.end(), r.begin(), r.end());
        const auto out = cmbw::simUnits(in, ed.unitTypes());
        std::vector<int> types;
        for (size_t i = 0; i + 36 <= out.size(); i += 36) types.push_back(out[i + 8] | out[i + 9] << 8);
        const std::vector<int> want = {7, 7, 41, 106, 131, 188, 176, 110, 149, 214};
        std::printf("      simulation units:");
        for (int t : types) std::printf(" %d", t);
        std::printf("\n");
        CHECK(types == want, "the mining simulation reads the mod's workers, depots and resources as the game's of their roles");
    }
    if (!ed.isOpen()) return 1;
    Tileset ts;
    ts.load(data, ed.era(), err);
    std::set<uint16_t> modGroups;
    std::map<uint16_t, int> alone;  // terrain -> its mod groups of it alone
    for (const auto& [g, t, other] : ts.groupTerrains) modGroups.insert(g), alone[t] += !other;
    const IsomTerrainTable* table = IsomTerrainTable::forEra(ed.era());
    uint16_t terrain = 0;
    int most = 0;
    for (const auto& [t, n] : alone)
        if (table && table->isTerrain(t) && n > most) terrain = t, most = n;
    CHECK(terrain != 0, "the map's tileset has mod tiles of one terrain alone");
    // The mod tiles at the places that differ from `from` (the strokes' places: the map has mod tiles of its own).
    auto modTiles = [&](const std::vector<uint16_t>& from) {
        const auto now = readTerrain(ed.chk(), "TILE").tiles;
        int n = 0;
        for (size_t k = 0; k < now.size() && k < from.size(); ++k) n += now[k] != from[k] && modGroups.count(uint16_t(now[k] >> 4)) > 0;
        return n;
    };
    const auto start = readTerrain(ed.chk(), "TILE").tiles;
    const size_t doodads = ed.doodads().size();
    // (the editor's brush, and the old engine's paint)
    for (int i = 0; i < 4; ++i) ed.paintBrush(ed.width() * 8 + i * 256, ed.height() * 8, terrain, Brush{Brush::Diamond, 8.0f});
    const int byBrush = modTiles(start);
    // (another terrain first, so that the old engine's paint changes the tiles there)
    uint16_t other = 1;
    while (other == terrain || !table->isTerrain(other)) ++other;
    for (int i = 0; i < 4; ++i) ed.paintTerrain(ed.width() * 8 + i * 256, ed.height() * 16, other, 8);
    const auto mid = readTerrain(ed.chk(), "TILE").tiles;
    for (int i = 0; i < 4; ++i) ed.paintTerrain(ed.width() * 8 + i * 256, ed.height() * 16, terrain, 8);
    const int byPaint = modTiles(mid);
    std::printf("      mod tiles placed: %d by the brush, %d by the old engine's paint (terrain %u)\n", byBrush, byPaint, unsigned(terrain));
    {
        // The doodads that stay are those the same strokes keep with the mod's tiles off (a stroke that changes the
        // terrain under a doodad takes it away, as on any map; the mod's tiles take none).
        Editor plain(data);
        plain.open(argv[2], err);
        Tileset& pt = const_cast<Tileset&>(plain.tileset());
        pt.groupTerrains.clear(), pt.groupPieces.clear(), pt.modTerrains.clear();
        for (int i = 0; i < 4; ++i) plain.paintBrush(plain.width() * 8 + i * 256, plain.height() * 8, terrain, Brush{Brush::Diamond, 8.0f});
        for (int i = 0; i < 4; ++i) plain.paintTerrain(plain.width() * 8 + i * 256, plain.height() * 16, other, 8);
        for (int i = 0; i < 4; ++i) plain.paintTerrain(plain.width() * 8 + i * 256, plain.height() * 16, terrain, 8);
        std::printf("      doodads: %zu, %zu after the strokes (%zu with the mod's tiles off)\n", doodads, ed.doodads().size(), plain.doodads().size());
        CHECK(ed.doodads().size() == plain.doodads().size(), "the doodads stay (their tiles get no mod tiles)");
    }
    {
        // The strokes make no tile of one terrain alone one of the mod's: the groups the mod's maps give a terrain are
        // other grounds and pieces put on it (Ash World's mud and plated floor edges on its Dirt), not its variants.
        Editor fresh(data);
        fresh.open(argv[2], err);
        const auto was = readTerrain(fresh.chk(), "TILE").tiles, now = readTerrain(ed.chk(), "TILE").tiles;
        int placed = 0, painted = 0, border = 0;
        for (size_t k = 0; k < now.size() && k < was.size(); ++k) {
            const uint16_t g = uint16_t(now[k] >> 4);
            if (now[k] == was[k] || !modGroups.count(g) || modGroups.count(uint16_t(was[k] >> 4))) continue;  // (became a mod tile)
            if (std::any_of(ts.groupPieces.begin(), ts.groupPieces.end(), [g](const auto& p) { return g == p[0] >> 4 || g == p[1] >> 4; })) continue;  // (a piece)
            if (std::any_of(ts.modTerrains.begin(), ts.modTerrains.end(), [&](const Tileset::ModTerrain& m) {
                    return std::any_of(m.pieces.begin(), m.pieces.end(), [&](const auto& p) { return now[k] == p[1] || now[k] == p[2]; });
                }))
                continue;  // (a mod terrain's piece: next to the map's own pieces of it, a terrain painted beside them keeps it)
            ++placed;
            const auto it = std::find_if(ts.groupTerrains.begin(), ts.groupTerrains.end(), [g](const auto& e) { return e[0] == g; });
            if (it == ts.groupTerrains.end() || (*it)[2] != 0) {
                ++border;
                std::printf("      tile %d,%d: %u.%u, was %u.%u\n", int(k % ed.width()), int(k / ed.width()), unsigned(now[k] >> 4), unsigned(now[k] & 15),
                            unsigned(was[k] >> 4), unsigned(was[k] & 15));
            }
            painted += it != ts.groupTerrains.end() && (*it)[1] == terrain;
        }
        std::printf("      %d mod tiles placed, %d of the painted terrain, %d of a border\n", placed, painted, border);
        CHECK(placed == 0, "no mod tile in the tiles of one terrain alone (the game's tiles there)");
    }
    {
        // A game terrain's brush puts no tile of a mod terrain (Asphalt's edge on Mud and Dirt in Jungle).
        std::set<uint16_t> own;
        for (const auto& m : ts.modTerrains)
            for (const auto& p : m.pieces)
                for (int side : {1, 2})
                    if (modGroups.count(uint16_t(p[size_t(side)] >> 4))) own.insert(p[size_t(side)]);
        int wrong = 0;
        for (uint16_t t = 1; table && t <= table->terrainCount(); ++t) {
            if (!table->isTerrain(t)) continue;
            Editor clean(data);
            clean.setTerrainOnly(true);
            if (!clean.newMap(64, 64, ts.era, 1, err)) continue;
            for (int i = 0; i < 6; ++i) clean.paintTerrain(700 + i * 64, 700 + i * 32, t, 5);
            for (uint16_t v : clean.terrain().tiles) wrong += own.count(v) ? 1 : 0;
        }
        CHECK(wrong == 0, "a game terrain's brush puts no tile of a mod terrain");
    }
    {
        // A game terrain has the game's tiles (TER-46), its borders too: each one painted in each tileset; no tile of a group
        // that the mod added (one that the game's isometric rules do not pick, or one of the mod's pieces for a game rect).
        int painted = 0, wrong = 0;
        for (uint16_t era = 0; era < 8; ++era) {
            const IsomTerrainTable* game = IsomTerrainTable::forEra(era);
            Editor painter(data);
            if (!game || !painter.newMap(128, 128, era, 1, err)) continue;
            std::set<uint16_t> modTiles;
            const IsomTiles* rects = IsomTiles::forTileset(painter.tileset());
            for (const auto& [left, right, rect] : painter.tileset().groupPieces)
                for (uint16_t v : {left, right})
                    if (rects && rects->rectsOf(uint16_t((v >> 4) & ~1u)).empty()) modTiles.insert(uint16_t(v >> 4));
            CHECK(!modTiles.empty() || era == 2, ("the mod has tile groups of its own in tileset " + std::to_string(era)).c_str());
            int spot = 0;
            for (uint16_t k = 1; k <= game->terrainCount(); ++k)
                if (game->isTerrain(k))
                    for (int i = 0; i < 4; ++i, ++spot) painter.paintBrush(300 + (spot % 8) * 480, 300 + (spot / 8) * 480, k, Brush{Brush::Diamond, 3.0f});
            for (uint16_t v : readTerrain(painter.chk(), "TILE").tiles) ++painted, wrong += modTiles.count(uint16_t(v >> 4)) != 0;
        }
        std::printf("      game terrains painted in the mod's tilesets: %d tiles, %d of the mod's\n", painted, wrong);
        CHECK(painted > 8 * 128 * 128 / 2 && wrong == 0, "a game terrain has the game's tiles on the mod's maps");
    }

    {
        // The mod's tiles cost little: a big stroke (a diamond of 24) after the first (which reads the tiles' looks).
        Editor big(data);
        big.open(argv[2], err);
        big.paintBrush(big.width() * 16, big.height() * 16, terrain, Brush{Brush::Diamond, 24.0f});
        const auto tilesBefore = readTerrain(big.chk(), "TILE").tiles;
        const auto t0 = std::chrono::steady_clock::now();
        big.paintBrush(big.width() * 16 + 64, big.height() * 16, terrain == 1 ? 2 : 1, Brush{Brush::Diamond, 24.0f});
        big.paintBrush(big.width() * 16 + 64, big.height() * 16, terrain, Brush{Brush::Diamond, 24.0f});
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 2;
        std::printf("      a stroke of a diamond of 24: %.1f ms\n", ms);
        int changedTiles = 0;
        const auto tilesAfter = readTerrain(big.chk(), "TILE").tiles;
        for (size_t k = 0; k < tilesAfter.size() && k < tilesBefore.size(); ++k) changedTiles += tilesAfter[k] != tilesBefore[k];
        std::printf("      (%d tiles changed)\n", changedTiles);
        CHECK(changedTiles > 500, "the big strokes changed the terrain");
        CHECK(ms < 150, "a big stroke with the mod's tiles takes less than 150 ms");
    }
    {
        // A mod terrain's pieces stand in for the game's rects only: none for another mod terrain's own tile groups.
        // (a fill of a game terrain's tiles is the game's: not counted)
        std::set<uint16_t> modGroupsOfPieces;
        const IsomTiles* gameRects = IsomTiles::forTileset(ts);
        for (const Tileset::ModTerrain& m : ts.modTerrains)
            for (const auto& p : m.pieces)
                for (uint16_t v : {p[1], p[2]})
                    if (gameRects && gameRects->rectsOf(uint16_t((v >> 4) & ~1u)).empty()) modGroupsOfPieces.insert(uint16_t(v >> 4));
        int crossed = 0;
        for (const Tileset::ModTerrain& m : ts.modTerrains)
            for (const auto& p : m.pieces)
                if (modGroupsOfPieces.count(p[0]) && ++crossed <= 3) std::printf("      (%s: a piece for group %u)\n", m.name.c_str(), unsigned(p[0]));
        if (!ts.modTerrains.empty()) CHECK(crossed == 0, "no mod terrain takes another mod terrain's tiles as its stand-in's");
    }
    {
        // The neighbor table is the one the maps give now (cmbw_neighbors --inc again after adding or changing terrains).
        const fs::path maps = fs::path(argv[1]).parent_path() / "Starcraft" / "Maps" / "CMBW-Root" / "CMBW-maps";
        if (fs::is_directory(maps)) {
            const auto learned = cmbw::learnPieceNeighbors(data, maps);
            std::array<Tileset, 8> tsets;
            size_t inTable = 0, missing = 0;
            for (uint16_t era = 0; era < 8; ++era)
                if (tsets[era].load(data, era, err)) inTable += tsets[era].pieceNeighbors.size();
            for (const auto& k : learned)
                missing += !tsets[k[0] & 7].pieceNeighbors.count(Tileset::pieceNeighborKey(k[1], k[2], k[3]));
            std::printf("      neighbor pairs: %zu in the table, %zu from the maps now (%zu not in the table)\n", inTable, learned.size(), missing);
            CHECK(inTable == learned.size() && missing == 0, "the neighbor table is the maps' (src/mods/cmbw_neighbors.inc)");
        }
    }
    for (const Tileset::ModTerrain& mt : ts.modTerrains) {
        // Each mod terrain of the tileset, painted on its ground (a big stroke, then small strokes side by side and over
        // each other): its pieces go in, and no tile of its stand-in is left (the set's missing rects: the null tile).
        // (not a variant: the brush takes it for its ground, from the terrain it is a variant of)
        if (mt.variantOf) continue;
        std::set<uint16_t> mine;
        for (const auto& [g, l, r] : mt.pieces) mine.insert(l), mine.insert(r);
        Editor e(data);
        e.open(argv[2], err);
        const int cx = e.width() * 16, cy = e.height() * 16;
        e.paintBrush(cx, cy, mt.ground, Brush{Brush::Diamond, 24.0f});
        e.paintBrush(cx - 300, cy - 150, mt.id, Brush{Brush::Diamond, 4.0f});
        for (int i = 0; i < 18; ++i)
            e.paintBrush(cx - 500 + (i % 6) * 100 + (i / 6) * 30, cy + 150 + (i / 6) * 80, mt.id, Brush{Brush::Diamond, float(1 + i % 3)});
        const auto tt = tileGroupTerrains(ts);
        const TerrainLayer lt = readTerrain(e.chk(), "TILE");
        Editor opened(data);  // (the map's own tiles: those the strokes did not change are not counted)
        opened.open(argv[2], err);
        const TerrainLayer ot = readTerrain(opened.chk(), "TILE");
        std::vector<uint8_t> underDoodad(lt.tiles.size(), 0);  // (a doodad's tiles stay as they are: not counted)
        for (const Doodad& d : e.doodads())
            if (const DoodadType* dt = e.doodadTypes().find(d.id)) {
                const int tx = (int(d.x) - dt->width * 16) / 32, ty = (int(d.y) - dt->height * 16) / 32;
                for (int r = 0; r < dt->height; ++r)
                    for (int c = 0; c < dt->width; ++c)
                        if (tx + c >= 0 && ty + r >= 0 && tx + c < lt.width && ty + r < lt.height) underDoodad[size_t(ty + r) * lt.width + tx + c] = 1;
            }
        int pieces = 0, standInLeft = 0;
        for (int y = std::max(0, cy / 32 - 14); y < cy / 32 + 14 && y < lt.height; ++y)
            for (int x = std::max(0, cx / 32 - 24); x < cx / 32 + 12 && x < lt.width; ++x) {
                const uint16_t v = lt.tiles[size_t(y) * lt.width + x], g = uint16_t(v >> 4);
                pieces += mine.count(v) != 0;
                standInLeft += !mine.count(v) && g < tt.size() && (tt[g][0] == mt.standIn || tt[g][1] == mt.standIn) &&
                               (mt.fill || tt[g][1]) &&  // (edges only: the stand-in's own tiles inside it)
                               ot.tiles[size_t(y) * lt.width + x] != v && !underDoodad[size_t(y) * lt.width + x] && [&] {
                                   const int rx = x / 2;  // (a rect with a corner of the mod terrain: its ISOM rect's corners)
                                   for (int dy = 0; dy <= 1; ++dy)
                                       for (int dx = 0; dx <= 1; ++dx)
                                           if (((rx + dx + y + dy) & 1) && e.terrainAt((rx + dx) * 64, (y + dy) * 32) == mt.id) return true;
                                   return false;
                               }();
                if (std::getenv("CMBW_OTHERS") && !mine.count(v) && !(g < tt.size() && tt[g][0] == mt.ground && !tt[g][1]))
                    std::printf("      (other tile %d,%d: %u.%u, terrains %u %u)\n", x, y, unsigned(g), unsigned(v & 15), g < tt.size() ? unsigned(tt[g][0]) : 0u,
                                g < tt.size() ? unsigned(tt[g][1]) : 0u);
            }
        if (std::getenv("CMBW_OTHERS")) {  // (the stand-in painted the same way, mod terrains off: its rects' groups)
            Editor g(data);
            g.open(argv[2], err);
            const_cast<Tileset&>(g.tileset()).modTerrains.clear();
            g.paintBrush(cx, cy, mt.ground, Brush{Brush::Diamond, 24.0f});
            g.paintBrush(cx - 300, cy - 150, mt.standIn, Brush{Brush::Diamond, 4.0f});
            for (int i = 0; i < 18; ++i)
                g.paintBrush(cx - 500 + (i % 6) * 100 + (i / 6) * 30, cy + 150 + (i / 6) * 80, mt.standIn, Brush{Brush::Diamond, float(1 + i % 3)});
            std::set<uint16_t> covered;
            for (const auto& p : mt.pieces) covered.insert(p[0]);
            std::map<uint16_t, int> uncovered;
            const TerrainLayer gt = readTerrain(g.chk(), "TILE");
            for (int y = std::max(0, cy / 32 - 14); y < cy / 32 + 14 && y < gt.height; ++y)
                for (int x = std::max(0, cx / 32 - 24) & ~1; x < cx / 32 + 12 && x < gt.width; x += 2) {
                    const uint16_t gg = uint16_t(gt.tiles[size_t(y) * gt.width + x] >> 4);
                    if (gg < tt.size() && tt[gg][1]) ++uncovered[gg];
                }
            for (const auto& [gg, n] : uncovered) std::printf("      (the stand-in's rect %u: %d, no block)\n", unsigned(gg), n);
        }
        TerrainLayer part;
        part.width = 40, part.height = 30;
        for (int y = 0; y < part.height; ++y)
            for (int x = 0; x < part.width; ++x) {
                const int sx = std::clamp(cx / 32 - 26 + x, 0, lt.width - 1), sy = std::clamp(cy / 32 - 15 + y, 0, lt.height - 1);
                part.tiles.push_back(lt.tiles[size_t(sy) * lt.width + sx]);
            }
        writePng(fs::path(argv[3]) / ("modterrain-" + std::to_string(mt.id) + ".png"), renderTerrain(ts, part));
        std::printf("      %s: %d of its tiles, %d tiles of its stand-in left\n", mt.name.c_str(), pieces, standInLeft);
        CHECK(pieces > 60 && standInLeft == 0, (mt.name + " paints on its ground with its own pieces only").c_str());
        {  // (Ctrl+click in its stroke picks it, also where mod terrains share tiles: the ISOM decides)
            const uint16_t picked = e.paletteTerrainAt(cx - 300, cy - 150);
            if (picked != mt.id) std::printf("      (Ctrl+click on %s picks terrain %u)\n", mt.name.c_str(), unsigned(picked));
            CHECK(picked == mt.id, ("Ctrl+click on " + mt.name + " picks it").c_str());
        }
        {  // (and its stand-in, painted plain beside it, picks the stand-in: the game terrain, not the mod terrain whose fill it is)
            Editor g(data);
            g.open(argv[2], err);
            const int gx = g.width() * 16, gy = g.height() * 16;
            g.paintBrush(gx, gy, mt.groundTemplate ? mt.groundTemplate : mt.ground < Tileset::kModTerrainIds ? mt.ground : 1, Brush{Brush::Diamond, 16.0f});
            g.paintBrush(gx, gy, mt.standIn, Brush{Brush::Diamond, 6.0f});
            const uint16_t picked = g.paletteTerrainAt(gx, gy);
            if (picked != mt.standIn) std::printf("      (Ctrl+click on plain %u picks terrain %u)\n", unsigned(mt.standIn), unsigned(picked));
            CHECK(picked == mt.standIn, ("Ctrl+click on plain stand-in of " + mt.name + " picks the game terrain").c_str());
        }
        {
            // Saved and opened again: the same tiles; the file's own ISOM values (past the game's shapes) only where the
            // mod terrain is (an edges-only one: not over the stand-in's own ground inside it and around).
            const fs::path saved = fs::path(argv[3]) / ("modterrain-" + std::to_string(mt.id) + ".scx");
            const IsomTiles* gameShapes = IsomTiles::forTileset(ts);
            auto savedIsom = [&](Editor& x) {  // (saved: its ISOM words)
                std::vector<uint16_t> words;
                Bytes raw2;
                if (x.save(saved, err) && readMapFile(saved, raw2, err)) {
                    const Chk sc = Chk::parse(raw2);
                    if (const Section* isom = sc.find("ISOM"))
                        for (size_t i = 0; i + 1 < isom->data.size(); i += 2) words.push_back(uint16_t(isom->data[i] | isom->data[i + 1] << 8));
                }
                return words;
            };
            int mineAll = 0, mineOpened = 0;
            for (uint16_t v : readTerrain(e.chk(), "TILE").tiles) mineAll += mine.count(v) != 0;
            for (uint16_t v : readTerrain(opened.chk(), "TILE").tiles) mineOpened += mine.count(v) != 0;
            // (the map's own mod terrains, and the ground's stroke: a mod terrain may be another one's ground)
            Editor grounded(data);
            grounded.open(argv[2], err);
            grounded.paintBrush(cx, cy, mt.ground, Brush{Brush::Diamond, 24.0f});
            // (the words that are a value past the game's shapes now and were another before the strokes)
            const std::vector<uint16_t> before = savedIsom(grounded), after = savedIsom(e);
            int own = 0;
            for (size_t i = 0; i < after.size() && i < before.size() && gameShapes; ++i)
                own += after[i] != before[i] && (after[i] >> 4) >= gameShapes->shapeCount();
            Editor back(data);
            const bool reopened = back.open(saved, err);
            int mineBack = 0;
            for (uint16_t v : readTerrain(back.chk(), "TILE").tiles) mineBack += mine.count(v) != 0;
            std::printf("      %s saved: %d ISOM values of its own more than the map's (%d of its tiles, the map's %d); opened again: %d\n",
                        mt.name.c_str(), own, mineAll, mineOpened, mineBack);
            int mineGrounded = 0;  // (its tiles after the ground's stroke: a fill of a game terrain's tiles is there before)
            for (uint16_t v : readTerrain(grounded.chk(), "TILE").tiles) mineGrounded += mine.count(v) != 0;
            CHECK(reopened && mineBack == mineAll && own > 0 && own <= 8 * std::max({1, mineAll - mineOpened, mineAll - mineGrounded}),
                  (mt.name + " is saved with its own ISOM values, near its tiles only").c_str());
            std::error_code rmEc;
            fs::remove(saved, rmEc);
        }
    }
    {
        // A mod terrain on a twin of its ground (the same inside and height, as Substructure on Jungle for Caution on
        // Substructure): painted there, the twin stays (the brush does not make it the ground the set was made on).
        auto height = [&](const Tileset::ModTerrain& m) {  // (the game terrain below it)
            uint16_t g = m.ground;
            for (int n = 0; n < 16; ++n)
                if (const Tileset::ModTerrain* o = ts.modTerrain(g)) g = o->ground;
            return g;
        };
        auto on = [&](const Tileset::ModTerrain& m, uint16_t id) {
            uint16_t g = m.ground;
            for (int n = 0; n < 16 && g; ++n) {
                if (g == id) return true;
                const Tileset::ModTerrain* o = ts.modTerrain(g);
                g = o ? o->ground : 0;
            }
            return false;
        };
        int cases = 0, broken = 0;
        for (const Tileset::ModTerrain& x : ts.modTerrains) {
            if (x.variantOf) continue;
            const Tileset::ModTerrain* g = ts.modTerrain(x.ground);
            if (!g || !g->fillKey || cases >= 4) continue;
            for (const Tileset::ModTerrain& twin : ts.modTerrains) {
                if (twin.variantOf) continue;
                if (twin.id == g->id || twin.id == x.id || twin.fillKey != g->fillKey || twin.standIn != g->standIn || height(twin) != height(*g) ||
                    (twin.groundTemplate ? twin.groundTemplate : twin.ground) != (g->groundTemplate ? g->groundTemplate : g->ground) ||
                    on(twin, g->id) || on(*g, twin.id))
                    continue;
                Editor e(data);
                if (!e.open(argv[2], err)) break;
                const int cx = e.width() * 16, cy = e.height() * 16;
                e.paintBrush(cx, cy, twin.ground, Brush{Brush::Diamond, 24.0f});
                e.paintBrush(cx, cy, twin.id, Brush{Brush::Diamond, 16.0f});
                e.paintBrush(cx, cy, x.id, Brush{Brush::Diamond, 4.0f});
                int asGround = 0, asTwin = 0;
                for (int y = cy / 32 - 12; y <= cy / 32 + 12; ++y)
                    for (int c = cx / 64 - 8; c <= cx / 64 + 8; ++c)
                        if ((c + y) & 1) asGround += e.terrainAt(c * 64, y * 32) == g->id, asTwin += e.terrainAt(c * 64, y * 32) == twin.id;
                // (and the ground painted against the twin: no third mod terrain between them, as X)
                Editor f(data);
                int others = 0;
                if (f.open(argv[2], err)) {
                    f.paintBrush(cx, cy, twin.ground, Brush{Brush::Diamond, 24.0f});
                    f.paintBrush(cx, cy, twin.id, Brush{Brush::Diamond, 12.0f});
                    f.paintBrush(cx + 12 * 32, cy, g->id, Brush{Brush::Diamond, 8.0f});
                    for (int y = cy / 32 - 12; y <= cy / 32 + 12; ++y)
                        for (int c = cx / 64 - 8; c <= cx / 64 + 16; ++c)
                            if ((c + y) & 1) {
                                const uint16_t at = f.terrainAt(c * 64, y * 32);
                                others += ts.modTerrain(at) && at != twin.id && at != g->id && !on(twin, at) && !on(*g, at);
                            }
                }
                ++cases;
                if (others) {
                    ++broken;
                    std::printf("      %s against %s: %d corners of another mod terrain between them\n", g->name.c_str(), twin.name.c_str(), others);
                }
                if (asGround || !asTwin) {
                    ++broken;
                    std::printf("      %s in %s: %d corners became %s, %d stay\n", x.name.c_str(), twin.name.c_str(), asGround, g->name.c_str(), asTwin);
                }
                break;
            }
        }
        if (cases) CHECK(broken == 0, "a mod terrain painted on a twin of its ground keeps the twin");
        // A game terrain as its ground: a mod terrain that is that terrain inside (its tiles and shapes, as High Dirt (Sand
        // Dunes) for Asphalt (High Dirt)) is a twin too.
        int gameCases = 0, gameBroken = 0;
        for (const Tileset::ModTerrain& x : ts.modTerrains) {
            if (ts.modTerrain(x.ground) || x.groundTemplate || gameCases >= 4) continue;  // (not a cliff)
            for (const Tileset::ModTerrain& twin : ts.modTerrains) {
                if (twin.variantOf) continue;
                if (twin.id == x.id || twin.standIn != x.ground || twin.fillKey != (0xFFFF0000u | x.ground) || twin.ground == x.ground || twin.groundTemplate || on(twin, x.id))
                    continue;  // (one on that terrain itself is a level higher: not a twin)
                Editor e(data);
                if (!e.open(argv[2], err)) break;
                const int cx = e.width() * 16, cy = e.height() * 16;
                e.paintBrush(cx, cy, twin.ground, Brush{Brush::Diamond, 24.0f});
                e.paintBrush(cx, cy, twin.id, Brush{Brush::Diamond, 16.0f});
                e.paintBrush(cx, cy, x.id, Brush{Brush::Diamond, 4.0f});
                int asGame = 0, asTwin = 0;
                for (int y = cy / 32 - 12; y <= cy / 32 + 12; ++y)
                    for (int c = cx / 64 - 8; c <= cx / 64 + 8; ++c)
                        if ((c + y) & 1) asGame += e.terrainAt(c * 64, y * 32) == x.ground, asTwin += e.terrainAt(c * 64, y * 32) == twin.id;
                ++gameCases;
                if (asGame || !asTwin) {
                    ++gameBroken;
                    std::printf("      %s in %s: %d corners became the game terrain, %d stay\n", x.name.c_str(), twin.name.c_str(), asGame, asTwin);
                }
                break;
            }
        }
        if (gameCases) CHECK(gameBroken == 0, "a mod terrain painted on a mod terrain that is its game ground inside keeps that terrain");
    }
    {
        // What stands on a terrain stands on every terrain with the same center tiles (MOD-131), in every tileset: Higher Dirt
        // on High Dirt that is on Dirt, on Crushed Rock or on Jungle. No other terrain comes with it, the tiles are the
        // ISOM's, and a map saved and opened again has the same terrains.
        // A drag with new variants keeps the two halves of each piece together (MOD-132), and detailed tiles at 0 percent are
        // none (MOD-133).
        int grounds = 0, wrong = 0, dragged = 0, broken = 0, detailed = 0, beside = 0, made = 0, filled = 0, away = 0, rims = 0, rimsLost = 0;
        int shapes = 0, cut = 0, mixes = 0, leftOver = 0, clicks = 0, redrawn = 0, spread = 0, guards = 0, past = 0, tight = 0, bothWays = 0, bothWrong = 0, savedOnly = 0, savedLost = 0;
        const int percent = detailedTilePercent();
        for (uint16_t era = 0; era < 8; ++era) {
            Editor base(data);
            if (!base.newMap(64, 64, era, 1, err) && !base.newMap(64, 64, era, 2, err)) continue;
            const Tileset& t = base.tileset();
            const IsomTerrainTable* table = base.isomTable();
            // (the game terrain under a mod terrain, and the mod terrains between, the top one last)
            auto way = [&](uint16_t id, std::vector<uint16_t>& over) {
                over.clear();
                for (const Tileset::ModTerrain* m = t.modTerrain(id); m && over.size() < 16; m = t.modTerrain(id)) over.insert(over.begin(), id), id = m->ground;
                return id;
            };
            std::vector<uint16_t> over;
            // (a copy, IsomTerrainTable::levelCopy, is the terrain that the brush has; what stands on a copy stands on the terrain)
            std::vector<IsomTerrainTable::Pair> pairs;
            for (IsomTerrainTable::Pair p : table->pairs())
                if (p.savedGround && table->baseOf(p.b) == p.b) p.a = table->baseOf(p.a), pairs.push_back(p);
            for (const IsomTerrainTable::Pair& p : pairs) {
                if (!p.savedGround) continue;
                Editor e(data);
                if (!e.newMap(64, 64, era, way(p.b, over), err)) continue;
                for (size_t i = 0; i < over.size(); ++i) e.paintBrush(1024, 1024, over[i], Brush{Brush::Diamond, i + 1 < over.size() ? 14.0f : 8.0f});
                auto terrains = [&](const IsomGrid& g) {
                    std::vector<uint16_t> all;
                    for (int y = 0; y < 64; ++y)
                        for (int x = 0; x < 32; ++x) all.push_back(g.terrainAt(x, y));
                    return all;
                };
                const std::vector<uint16_t> before = terrains(e.isomGrid());
                e.paintBrush(1024, 1024, p.a, Brush{Brush::Diamond, 2.0f});
                const std::vector<uint16_t> after = terrains(e.isomGrid());
                bool ok = std::find(after.begin(), after.end(), p.a) != after.end();
                for (uint16_t v : after) ok = ok && (v == p.a || std::find(before.begin(), before.end(), v) != before.end());
                for (uint8_t v : e.tilesNotFromIsom()) ok = ok && !v;
                IsomGrid again;
                again.setTileset(&t), again.setTable(table);
                ok = ok && again.load(e.chk(), err) && terrains(again) == after;
                ++grounds;
                // (the same tile groups as on the terrain's own ground: a wall keeps its lowest row)
                // (a variant of a wall's shadow can look like plain ground, and is then saved as a ground tile: each try has other
                // variants, and a wrong shape is wrong in all of them)
                // (which tiles in the middle are not the ground's; empty: no such map)
                const auto patch = [&](uint16_t ground) {
                    std::vector<bool> out;
                    Editor m(data);
                    if (!m.newMap(64, 64, era, way(ground, over), err)) return out;
                    for (size_t i = 0; i < over.size(); ++i) m.paintBrush(1024, 1024, over[i], Brush{Brush::Diamond, i + 1 < over.size() ? 14.0f : 8.0f});
                    const auto groupsAt = [&] {
                        const TerrainLayer tile = readTerrain(m.chk(), "TILE");
                        std::vector<int> all;
                        for (int y = 26; y < 39; ++y)
                            for (int x = 26; x < 38; ++x) all.push_back(tile.tiles[size_t(y) * 64 + size_t(x)] >> 4);
                        return all;
                    };
                    const std::vector<int> was = groupsAt();
                    const std::set<int> plain(was.begin(), was.end());
                    m.paintBrush(1024, 1024, p.a, Brush{Brush::Diamond, 2.0f});
                    for (int g : groupsAt()) out.push_back(!plain.count(g));
                    return out;
                };
                if (std::vector<bool> home = patch(p.savedGround); !home.empty()) {
                    ++shapes;
                    constexpr int kTries = 8;
                    int tries = 1;
                    while (patch(p.b) != home && tries <= kTries) ++tries, home = patch(p.savedGround);
                    if (tries > kTries) ++cut, std::printf("      %s on %s: not the shape it has on %s\n", table->terrainName(p.a), table->terrainName(p.b), table->terrainName(p.savedGround));
                    else if (tries > 1) std::printf("      %s on %s: the shape it has on %s at try %d\n", table->terrainName(p.a), table->terrainName(p.b), table->terrainName(p.savedGround), tries);
                }
                if (!ok) ++wrong, std::printf("      %s on %s: not right\n", table->terrainName(p.a), table->terrainName(p.b));
                // The other way: the terrain on its own ground, and what is under the other ground painted beside its edge.
                // It does not bring the other ground (the plateau's whole edge was made again with it).
                const auto count = [&](const Editor& m) {
                    const std::vector<uint16_t> all = terrains(m.isomGrid());
                    return std::count(all.begin(), all.end(), p.b);
                };
                const Tileset::ModTerrain* other = t.modTerrain(p.b);
                const auto to = other ? table->path(other->ground, p.savedGround) : std::vector<uint16_t>();
                Editor own(data);
                if (other && std::find(to.begin(), to.end(), p.b) == to.end() && own.newMap(64, 64, era, way(p.a, over), err)) {
                    for (size_t i = 0; i < over.size(); ++i) own.paintBrush(1024, 1024, over[i], Brush{Brush::Diamond, i + 1 < over.size() ? 14.0f : 10.0f});
                    if (!count(own)) {
                        own.paintBrush(1024 + 256, 1024, other->ground, Brush{Brush::Diamond, 2.0f});
                        ++beside;
                        if (const auto n = count(own)) ++made, std::printf("      %s beside %s made %s (%d)\n", table->terrainName(other->ground), table->terrainName(p.a), table->terrainName(p.b), int(n));
                    }
                }
                // And on the other ground, with a rim of it one corner wide: painting on the rim keeps that ground, and does not
                // bring the terrain's own.
                Editor rim(data);
                if (other && std::find(to.begin(), to.end(), p.b) == to.end() && rim.newMap(64, 64, era, way(p.b, over), err)) {
                    for (size_t i = 0; i < over.size(); ++i) rim.paintBrush(1024, 1024, over[i], Brush{Brush::Diamond, i + 1 < over.size() ? 14.0f : 8.0f});
                    rim.paintBrush(1024, 1024, p.a, Brush{Brush::Diamond, 7.0f});
                    const auto ownCount = [&] {
                        const std::vector<uint16_t> all = terrains(rim.isomGrid());
                        return std::count(all.begin(), all.end(), p.savedGround);
                    };
                    if (!ownCount()) {
                        rim.paintBrush(1024 + 480, 1024, other->ground, Brush{Brush::Diamond, 1.0f});
                        ++rims;
                        if (const auto n = ownCount()) ++rimsLost, std::printf("      %s at the rim of %s on %s brought %s (%d)\n", table->terrainName(other->ground), table->terrainName(p.a), table->terrainName(p.b), table->terrainName(p.savedGround), int(n));
                    }
                }
            }
            // Several terrains dragged across each other on one of those grounds: each tile is its rect's terrain (a wall that a
            // later terrain took away left squares of its template's ground).
            std::set<uint16_t> on;
            for (const IsomTerrainTable::Pair& p : pairs)
                if (p.savedGround) on.insert(p.b);
            for (uint16_t ground : on) {
                Editor mix(data);
                if (!mix.newMap(128, 128, era, way(ground, over), err)) continue;
                for (size_t i = 0; i < over.size(); ++i) mix.paintBrush(2048, 2048, over[i], Brush{Brush::Diamond, i + 1 < over.size() ? 30.0f : 22.0f});
                std::set<int> plain;
                for (int y = 60; y < 68; ++y)
                    for (int x = 60; x < 68; ++x) plain.insert(mix.terrain().tiles[size_t(y) * 128 + size_t(x)] >> 4);
                std::vector<uint16_t> several;
                for (const IsomTerrainTable::Pair& p : pairs)
                    if (p.savedGround && p.b == ground) several.push_back(p.a);
                for (size_t i = 0; i < several.size(); ++i) {
                    const double angle = 3.14159 * double(i) / double(several.size());
                    for (int d = -20; d <= 20; ++d) mix.paintBrush(2048 + int(std::cos(angle) * d * 40), 2048 + int(std::sin(angle) * d * 20), several[i], Brush{Brush::Diamond, 1.0f});
                }
                const std::vector<uint8_t> strange = mix.tilesNotFromIsom();
                int n = 0;
                for (size_t i = 0; i < strange.size(); ++i) n += strange[i] && !plain.count(mix.terrain().tiles[i] >> 4);
                ++mixes;
                if (n) leftOver += n, std::printf("      %d terrains dragged on %s: %d tiles of another ground\n", int(several.size()), table->terrainName(ground), n);
            }
            // With the edges of such a plateau protected, a brush inside (each corner of it) changes nothing at or past them, also beside the edge,
            // and painting the ground back gives the plateau back (TER-42).
            for (const IsomTerrainTable::Pair& p : pairs) {
                if (!p.savedGround) continue;
                {
                    const double at = 0.85;
                    Editor g(data);
                    if (!g.newMap(96, 96, era, way(p.b, over), err)) continue;
                    for (size_t i = 0; i < over.size(); ++i) g.paintBrush(1536, 1536, over[i], Brush{Brush::Diamond, i + 1 < over.size() ? 20.0f : 10.0f});
                    const std::vector<uint8_t> edge = g.edgeTiles();
                    std::vector<uint8_t> inside(edge.size(), 0);
                    std::vector<int> queue{48 * 96 + 48};
                    if (edge[size_t(queue[0])]) continue;
                    inside[size_t(queue[0])] = 1;
                    while (!queue.empty()) {
                        const int i = queue.back();
                        queue.pop_back();
                        for (int d : {1, -1, 96, -96})
                            if (const int j = i + d; j >= 0 && j < 96 * 96 && !inside[size_t(j)] && !edge[size_t(j)]) inside[size_t(j)] = 1, queue.push_back(j);
                    }
                    g.setProtectedTiles(edge);
                    const std::vector<uint16_t> was = g.terrain().tiles;
                    const auto stroke = [&](uint16_t id) {
                        for (int k = -10; k <= 10; ++k) {
                            const int x = 1536 + int(640 * at * (1 - std::abs(k) * 0.06)), y = 1536 + int(320 * at * k * 0.06);
                            bool within = true;
                            for (auto [cx, cy] : g.isomGrid().brushCorners(x, y, Brush{Brush::Diamond, 1.0f}))
                                for (int dy : {-1, 0})
                                    for (int dx = -2; dx < 2; ++dx) {
                                        const size_t i = size_t((cy + dy) * 96 + cx * 2 + dx);
                                        within = within && (inside[i] || edge[i]);
                                    }
                            if (within) g.paintBrush(x, y, id, Brush{Brush::Diamond, 1.0f}), ++guards;
                        }
                    };
                    stroke(p.a);
                    int n = 0;
                    for (size_t i = 0; i < was.size(); ++i) n += !inside[i] && g.terrain().tiles[i] != was[i];
                    stroke(p.b);
                    int left = 0;
                    for (size_t i = 0; i < was.size(); ++i) left += (g.terrain().tiles[i] >> 4) != (was[i] >> 4);
                    if (n) past += n, std::printf("      %s on %s, protected edge: %d tiles changed at or past it\n", table->terrainName(p.a), table->terrainName(p.b), n);
                    if (left) tight += left, std::printf("      %s on %s at %.2f: %d tiles not the plateau's after painting back\n", table->terrainName(p.a), table->terrainName(p.b), at, left);
                }
            }
            // A fill of a large area far from every ground of the terrain: its own ground at the edges, also with thousands
            // of corners (the sum that chooses the ground was too large for an int).
            for (size_t i = 0; i < pairs.size(); ++i) {
                const IsomTerrainTable::Pair& p = pairs[i];
                if (!p.savedGround || (i && pairs[i - 1].a == p.a && pairs[i - 1].savedGround)) continue;
                uint16_t far = 0;  // (a game terrain that is none of its grounds)
                const auto grounds = table->groundsOf(p.a);
                for (uint16_t g = 1; g < 64 && !far; ++g)
                    if (table->isTerrain(g) && table->distance(g, p.a) > 1 && table->distance(g, p.a) < 6 && std::find(grounds.begin(), grounds.end(), g) == grounds.end()) far = g;
                Editor big(data);
                if (!far || !big.newMap(128, 128, era, far, err)) continue;
                IsomGrid g;
                g.setTileset(&t), g.setTable(table);
                if (!g.load(big.chk(), err)) continue;
                std::vector<CornerValue> all;
                for (int y = 8; y < 120; ++y)
                    for (int x = 6; x < 58; ++x)
                        if ((x + y) & 1) all.push_back({x, y, p.a});
                g.apply(all);
                ++filled;
                int like = 0;
                for (int y = 0; y < 128; ++y)
                    for (int x = 0; x < 64; ++x) like += ((x + y) & 1) && table->sameGround(p.a, g.terrainAt(x, y));
                if (like) ++away, std::printf("      a fill of %s: %d corners of another ground\n", table->terrainName(p.a), like);
                break;  // (one for each tileset)
            }
            // The ISOM values of a border that no edit makes any more (a ground at another height, MOD-137): 14 shapes, which name
            // two terrains and have a rect of the game's.
            for (uint16_t s = 1; s < IsomTerrainTable::kUnsavedShapes; ++s) {
                const auto c = table->corners(s);
                if (!c[0] || table->shapeFor(c)) continue;
                uint16_t left = 0, right = 0, tag = 0;
                ++savedOnly, savedLost += table->linked(c[0], c[0] == c[1] ? c[0] == c[2] ? c[3] : c[2] : c[1]) || !table->templateRect(s, s, left, right, tag) || !tag;
            }
            // Two terrains that stand on each other (High Crushed Rock and High Dirt (Crushed Rock)): the painted one is on the
            // other, level or raised as on its own ground, and stays that in later edits, undo, a drag, a fill and a saved map.
            for (const IsomTerrainTable::Pair& p : table->pairs()) {
                if (!p.copyOf) continue;
                const uint16_t top = p.copyOf, low = p.b, copy = p.a;
                using Corners = std::vector<uint16_t>;
                const auto exact = [&](const IsomGrid& g) {
                    Corners all;
                    for (int y = 0; y <= 96; ++y)
                        for (int x = 0; x <= 48; ++x) all.push_back(g.exactTerrainAt(x, y));
                    return all;
                };
                const auto has = [&](const Editor& m, uint16_t id) {
                    const Corners all = exact(m.isomGrid());
                    return std::count(all.begin(), all.end(), id);
                };
                const auto brush = [](Editor& m, uint16_t id, float size, int dx = 0, int dy = 0) { m.paintBrush(1536 + dx, 1536 + dy, id, Brush{Brush::Diamond, size}); };
                const auto plateau = [&](Editor& m, uint16_t id) {
                    if (!m.newMap(96, 96, era, way(id, over), err)) return false;
                    for (size_t i = 0; i < over.size(); ++i) brush(m, over[i], i + 1 < over.size() ? 20.0f : 11.0f);
                    return true;
                };
                const auto same = [&](Editor& m) {  // (opened again: the same terrains; its tiles are the ISOM's)
                    IsomGrid again;
                    again.setTileset(&t), again.setTable(table);
                    bool ok = again.load(m.chk(), err) && exact(again) == exact(m.isomGrid());
                    for (uint8_t v : m.tilesNotFromIsom()) ok = ok && !v;
                    return ok;
                };
                const auto check = [&](bool ok, const char* what) {
                    ++bothWays;
                    if (!ok) ++bothWrong, std::printf("      %s and %s: %s\n", table->terrainName(top), table->terrainName(low), what);
                };
                Editor level(data), raised(data);
                if (!plateau(level, low) || !plateau(raised, top)) continue;
                const auto lowBefore = has(level, low);
                brush(level, top, 3);
                check(has(level, copy) > 0 && !has(level, top) && has(level, low) + has(level, copy) == lowBefore && same(level), "painted on the other one is not level");
                const Corners levelWas = exact(level.isomGrid());
                const std::vector<uint16_t> levelTiles = level.terrain().tiles;
                brush(level, low, 1, 256), brush(level, top, 1, 160, 40);
                check(!has(level, top) && has(level, copy) > 0 && same(level), "a later edit beside the level border changes it");
                level.undo(), level.undo();
                check(exact(level.isomGrid()) == levelWas && level.terrain().tiles == levelTiles, "undo does not bring the level border back");
                level.beginTerrainStroke();
                for (int k = 0; k < 10; ++k) brush(level, top, 1, 32 * k);
                level.endTerrainStroke();
                check(!has(level, top) && has(level, copy) > 0 && same(level), "a drag from the level patch is not level");
                level.fillTerrain(1536, 1536, low);
                check(!has(level, copy) && !has(level, top) && has(level, low) == lowBefore && same(level), "a fill of the level patch with its ground leaves some of it");

                brush(raised, low, 4);
                check(has(raised, low) > 0 && has(raised, top) > 0 && !has(raised, copy) && same(raised), "the other one on it is not raised");
                const Corners raisedWas = exact(raised.isomGrid());
                const auto steps = raised.undoSteps();
                brush(raised, top, 1, 224), brush(raised, low, 1, -352);
                check(raised.undoSteps() == steps + 2, "the edits beside the raised border change nothing");
                check(has(raised, low) > 0 && !has(raised, copy) && same(raised), "a later edit beside the raised border changes it");
                raised.undo(), raised.undo();
                check(exact(raised.isomGrid()) == raisedWas, "undo does not bring the raised border back");
                // (level on the raised one, then dragged out past the plateau's edge: the plateau comes along, level all the way)
                brush(raised, top, 1);
                check(has(raised, copy) > 0 && has(raised, top) > 0 && same(raised), "it is not level on the raised one");
                const auto plateauWas = has(raised, top);
                raised.beginTerrainStroke();
                for (int k = 0; k < 16; ++k) brush(raised, top, 1, 32 * k);
                raised.endTerrainStroke();
                bool mixed = false;  // (the level one beside the raised one: two kinds in one patch)
                for (int y = 1; y < 96; ++y)
                    for (int x = 1; x < 48; ++x)
                        if (raised.isomGrid().exactTerrainAt(x, y) == copy)
                            for (int d : {-1, 1}) mixed = mixed || raised.isomGrid().exactTerrainAt(x + d, y - 1) == top || raised.isomGrid().exactTerrainAt(x + d, y + 1) == top;
                check(!mixed && same(raised), "a drag past the plateau's edge leaves two kinds of it");
                check(has(raised, copy) > 0 && has(raised, top) >= plateauWas, "a drag past the plateau's edge cuts the plateau");
                // Select terrain has the level patch as the terrain (TER-125).
                Editor from(data), field(data);
                if (!plateau(from, low) || !plateau(field, top)) continue;
                brush(from, top, 2);
                const auto patch = has(from, copy);
                check(int(from.isomGrid().cornersOfTerrain(top).size()) == int(patch) && from.isomGrid().terrainAtPixel(1536, 1536) == top, "its corners are not in Select terrain");
                // Copied with its ground, onto a field of the terrain itself: level there too. The same in a map layer that moves.
                const Rect area{1536 - 384, 1536 - 192, 1536 + 384, 1536 + 192};
                field.copyTerrain(Rect{1536 - 64, 1536 - 32, 1536 + 64, 1536 + 32}, false, false);
                field.setTerrainCopies(from.copyTerrain(area, false, false) ? from.terrainCopies() : field.terrainCopies());
                field.pasteTerrain(1536, 1536, true, Editor::PasteAt::Middle);
                check(has(field, copy) == patch && has(field, top) > 0 && same(field), "pasted on a field of it, it is not level");
                // Copied from a place with none of that ground, onto it: level, as the brush makes it.
                Editor onto(data), source(data);
                if (plateau(onto, low) && plateau(source, top)) {
                    source.copyTerrain(Rect{1536 - 128, 1536 - 64, 1536 + 128, 1536 + 64}, false, false);
                    onto.setTerrainCopies(source.terrainCopies());
                    onto.pasteTerrain(1536, 1536, true, Editor::PasteAt::Middle);
                    check(has(onto, copy) > 0 && !has(onto, top) && same(onto), "pasted alone on the other one, it is not level");
                }
                // A raised one copied with the terrain around it, onto the other one: still raised.
                Editor up(data), other(data);
                if (plateau(up, top) && plateau(other, low)) {
                    brush(up, low, 2);
                    up.copyTerrain(Rect{1536 - 320, 1536 - 160, 1536 + 320, 1536 + 160}, false, false);
                    other.setTerrainCopies(up.terrainCopies());
                    other.pasteTerrain(1536, 1536, true, Editor::PasteAt::Middle);
                    check(has(other, top) > 0 && !has(other, copy) && same(other), "a raised one pasted with its ground is not raised");
                }
                Editor layered(data);
                if (plateau(layered, top)) {
                    const Bytes ground = layered.layerBaseNow();
                    LayerStack stack;
                    MapLayer& l = stack.add("Level", 0);
                    for (int y = 42; y <= 54; ++y)
                        for (int x = 18; x <= 30; ++x)
                            if (((x + y) & 1) && std::abs(x - 24) + std::abs(y - 48) <= 6) l.corners[{x, y}] = std::abs(x - 24) + std::abs(y - 48) <= 2 ? top : low;
                    check(layered.composeLayers(ground, stack) && has(layered, copy) > 0 && has(layered, top) > 0 && same(layered), "in a layer over a field of it, it is not level");
                    const auto once = exact(layered.isomGrid());
                    check(layered.composeLayers(ground, stack) && exact(layered.isomGrid()) == once, "a layer made again changes it");
                }
                // One corner of the ground in a large level patch: whole after the map is opened again.
                Editor hole(data);
                if (!plateau(hole, low)) continue;
                brush(hole, top, 6), brush(hole, low, 0.5f, 64);
                check(has(hole, copy) > 0 && !hole.invalidTerrain() && same(hole), "one corner of the ground in it is not right when opened again");
                // Protected tiles in the level patch: a brush of the terrain that joins it with the terrain itself leaves them.
                Editor guard(data);
                if (!plateau(guard, top)) continue;
                brush(guard, low, 7), brush(guard, top, 2);
                std::vector<uint8_t> keep(96 * 96, 0);
                for (int y = 47; y <= 48; ++y)
                    for (int x = 46; x <= 49; ++x) keep[size_t(y) * 96 + size_t(x)] = 1;
                const std::vector<uint16_t> tilesWas = guard.terrain().tiles;
                guard.setProtectedTiles(keep);
                for (int k = 3; k < 10; ++k) brush(guard, top, 1, 64 * k);
                bool stays = true;
                for (size_t i = 0; i < keep.size(); ++i) stays = stays && (!keep[i] || guard.terrain().tiles[i] == tilesWas[i]);
                check(stays, "protected tiles in it change");
                // What stands on it stands on its patch there too, and brings a level ring.
                for (const IsomTerrainTable::Pair& q : table->pairs()) {
                    if (q.b != copy) continue;
                    Editor m(data);
                    if (!plateau(m, low)) continue;
                    brush(m, q.a, 2);
                    check(has(m, q.a) > 0 && !has(m, top) && has(m, low) > 0 && same(m), table->terrainName(q.a));
                }
            }
            // A click with the smallest brush on its own terrain: new variants for the rect under the mouse only (with Stable
            // turns too, where the brush itself goes to the grid: that rect and its copy).
            for (const Tileset::ModTerrain& m : t.modTerrains) {
                Editor e(data);
                if (!e.newMap(64, 64, era, way(m.id, over), err)) continue;
                for (uint16_t id : over) e.paintBrush(1024, 1024, id, Brush{Brush::Diamond, 12.0f});
                const Brush half{Brush::Diamond, 0.5f};
                const int turns = 1 + clicks % 2, x = 1024 + (clicks & 2 ? 40 : 90), y = 1024 + (clicks & 4 ? 9 : 40);
                e.setTurns(turns), e.setStableTurns(turns > 1);
                if (!e.brushAllTerrain(x, y, half, m.id)) continue;
                ++clicks;
                bool any = false;
                for (uint32_t seed = 1; seed <= 12; ++seed) {
                    const std::vector<uint16_t> was = e.terrain().tiles;
                    e.rerollTerrain(x, y, half, seed), e.paintBrush(x, y, m.id, half);
                    for (size_t i = 0; i < was.size(); ++i)
                        if (e.terrain().tiles[i] != was[i]) {
                            any = true;
                            const int rx = int(i % 64) / 2, ry = int(i / 64);
                            spread += !(rx == x / 64 && ry == y / 32) && !(turns > 1 && rx == 31 - x / 64 && ry == 63 - y / 32);
                        }
                }
                redrawn += any;
            }
            setDetailedTilePercent(0);
            for (const Tileset::ModTerrain& m : t.modTerrains) {
                Editor e(data);
                if (!e.newMap(64, 64, era, way(m.ground, over), err)) continue;
                for (uint16_t id : over) e.paintBrush(1024, 1024, id, Brush{Brush::Diamond, 14.0f});
                std::set<std::pair<uint16_t, uint16_t>> pairs;
                std::set<uint16_t> halves;
                for (const auto& q : m.pieces) pairs.insert({q[1], q[2]}), halves.insert(q[1]), halves.insert(q[2]);
                const auto rare = t.detailedPieces(m);
                const Brush two{Brush::Diamond, 2.0f};
                e.beginTerrainStroke();
                for (int k = 0; k < 40; ++k) {
                    const int x = 700 + (k < 20 ? k : 40 - k) * 32, y = 900 + k * 8;
                    if (e.brushAllTerrain(x, y, two, m.id)) e.rerollTerrain(x, y, two, uint32_t(k + 1));
                    e.paintBrush(x, y, m.id, two);
                }
                e.endTerrainStroke();
                ++dragged;
                const TerrainLayer tile = readTerrain(e.chk(), "TILE");
                int bad = 0, seen = 0;
                for (size_t i = 0; i + 1 < tile.tiles.size(); i += 2) {
                    const std::pair<uint16_t, uint16_t> q{tile.tiles[i], tile.tiles[i + 1]};
                    // (a tile of the game's groups can be the ground's)
                    bad += (q.first >> 4) >= 1024 && halves.count(q.first) && halves.count(q.second) && !pairs.count(q);
                    seen += (q.first >> 4) >= 1024 && rare.count(q) != 0;
                }
                // (a set whose only pieces for some rect are detailed ones has them there)
                std::map<uint16_t, bool> plain;
                for (const auto& q : m.pieces) plain[q[0]] = plain[q[0]] || !rare.count({q[1], q[2]});
                const bool allPlain = std::all_of(plain.begin(), plain.end(), [](const auto& q) { return q.second; });
                broken += bad, detailed += allPlain ? seen : 0;
                if (bad || (seen && allPlain)) std::printf("      %s dragged: %d broken pieces, %d detailed\n", m.name.c_str(), bad, seen);
            }
            setDetailedTilePercent(percent);
        }
        std::printf("      %d grounds by their center tiles, %d terrains dragged\n", grounds, dragged);
        CHECK(grounds > 0 && wrong == 0, "what stands on a terrain stands on every terrain with the same center tiles");
        CHECK(shapes > 0 && cut == 0, "a terrain has the same shape on each of its grounds, with the lowest row of its walls");
        std::printf("      %d grounds with several terrains dragged; %d clicks with brush 0.5, %d with new variants, %d tiles beside\n", mixes, clicks, redrawn, spread);
        CHECK(mixes > 0 && leftOver == 0, "terrains dragged across each other leave no tiles of another ground");
        std::printf("      %d strokes inside a protected edge\n", guards);
        CHECK(guards > 0 && past == 0 && tight == 0, "a brush inside a protected edge changes nothing past it, and painting back restores the plateau");
        std::printf("      %d checks of two terrains that stand on each other\n", bothWays);
        CHECK(bothWrong == 0, "of two terrains that stand on each other, the painted one is on the other, and stays so");  // (0 checks: the rules have no such two)
        CHECK(savedOnly > 0 && savedLost == 0, "the borders at another height, which only saved maps have, keep their terrains and tiles");
        CHECK(clicks > 0 && spread == 0 && redrawn * 2 > clicks, "a click with brush 0.5 gives new variants only to the place under the mouse");
        std::printf("      %d painted beside, %d at a rim, %d fills\n", beside, rims, filled);
        CHECK(beside > 0 && made == 0, "terrain painted beside a plateau does not bring another ground with the same center tiles");
        CHECK(rims > 0 && rimsLost == 0, "terrain painted at a thin rim keeps the ground that the plateau stands on");
        CHECK(filled > 0 && away == 0, "a large fill has the terrain's own ground at its edges");
        CHECK(dragged > 0 && broken == 0, "a drag with new variants keeps each piece of a mod terrain whole");
        CHECK(detailed == 0, "detailed tiles at 0 percent: none in a mod terrain");
    }
    {
        // The mapper's detailed marks (MOD-134): before the tile group's own say, and kept by the rules file. No mark: the file
        // stays the version that other builds read.
        Editor e(data);
        CHECK(e.newMap(64, 64, 3, 2, err), "a map for the detailed marks");
        const Tileset& t = e.tileset();
        namespace tr = stardraft::terrainrules;
        tr::Rules rules;
        rules.tilesets.push_back(tr::rulesOf(t));
        const auto plainBytes = tr::write(rules);
        int marked = 0, right = 0;
        for (tr::Terrain& x : rules.tilesets[0].terrains) {
            if (x.t.pieces.empty()) continue;
            const TerrainPiece p = x.t.pieces.front();
            const std::pair<uint16_t, uint16_t> tiles{p[1], p[2]};
            const bool was = t.detailedPieces(x.t).count(tiles) > 0;
            x.t.detailedMarks[tiles] = !was, x.t.detailedMarks[{65535, 65535}] = true;  // (the second: of no piece it has)
            ++marked, right += (t.detailedPieces(x.t).count(tiles) > 0) == !was;
        }
        tr::Rules again;
        const auto bytes = tr::write(rules);
        CHECK(marked > 0 && right == marked, "a detailed mark goes before the tile group");
        CHECK(plainBytes[4] < 6 && bytes[4] == 6 && tr::read(bytes, again, err), "only a file with detailed marks is version 6");
        bool same = again.tilesets.size() == 1 && again.tilesets[0].terrains.size() == rules.tilesets[0].terrains.size();
        for (size_t i = 0; same && i < again.tilesets[0].terrains.size(); ++i) {
            auto want = rules.tilesets[0].terrains[i].t.detailedMarks;
            want.erase({65535, 65535});
            same = again.tilesets[0].terrains[i].t.detailedMarks == want && again.tilesets[0].terrains[i].t.pieces == rules.tilesets[0].terrains[i].t.pieces;
        }
        CHECK(same, "the rules file keeps the detailed marks of the pieces that it has");
    }
    if (const Tileset::ModTerrain* asphalt = ed.era() == 3 && !ts.modTerrains.empty() ? &ts.modTerrains[0] : nullptr) {
        // Ash World's Asphalt (the mod's brush set Asphalt-1-dirt, in the terrain list): painted on Dirt, its rects are the
        // set's pieces; Dirt painted beside it keeps it Asphalt; Lava painted is Lava.
        std::set<uint16_t> mine;
        for (const auto& [g, l, r] : asphalt->pieces) mine.insert(l), mine.insert(r);
        Editor a(data);
        a.open(argv[2], err);
        const int cx = a.width() * 16, cy = a.height() * 16;
        a.paintBrush(cx, cy, 2, Brush{Brush::Diamond, 20.0f});
        a.paintBrush(cx, cy, asphalt->id, Brush{Brush::Diamond, 4.0f});
        auto count = [&](const Editor& e) {
            int n = 0;
            for (uint16_t v : readTerrain(e.chk(), "TILE").tiles) n += mine.count(v) != 0;
            return n;
        };
        // Small strokes side by side and over each other (the set's edges meeting other edges): no Lava tile is left.
        for (int i = 0; i < 24; ++i)
            a.paintBrush(cx - 700 + (i % 8) * 90 + (i / 8) * 30, cy + 500 + (i / 8) * 70, asphalt->id, Brush{Brush::Diamond, float(1 + i % 3)});
        int lavaLeft = 0;
        {
            const auto tt = tileGroupTerrains(ts);
            const TerrainLayer lt = readTerrain(a.chk(), "TILE");
            for (int y = cy / 32 + 10; y < cy / 32 + 26 && y < lt.height; ++y)
                for (int x = std::max(0, cx / 32 - 26); x < cx / 32 + 6 && x < lt.width; ++x) {
                    const uint16_t g = uint16_t(lt.tiles[size_t(y) * lt.width + x] >> 4);
                    lavaLeft += g < tt.size() && (tt[g][0] == 3 || tt[g][1] == 3);
                }
        }
        std::printf("      Lava tiles left among small Asphalt strokes: %d\n", lavaLeft);
        CHECK(lavaLeft == 0, "small Asphalt strokes leave no Lava tile (the set's missing rects take the nearest piece)");
        const int painted = count(a);
        a.paintBrush(cx + 300, cy, 2, Brush{Brush::Diamond, 3.0f});  // Dirt over its east edge
        const int afterDirt = count(a);
        a.paintBrush(cx + 900, cy, 3, Brush{Brush::Diamond, 3.0f});  // Lava away from it
        const int afterLava = count(a);
        writePng(fs::path(argv[3]) / "asphalt.png", renderTerrain(ts, readTerrain(a.chk(), "TILE")));
        std::printf("      Asphalt tiles: %d painted, %d after Dirt beside it, %d after Lava away from it\n", painted, afterDirt, afterLava);
        std::printf("      Ash World's first terrain: %s, stand-in %u\n", asphalt->name.c_str(), unsigned(asphalt->standIn));
        CHECK(painted > 40, "the Asphalt brush puts the mod's asphalt pieces in");
        CHECK(afterDirt > painted / 2, "Dirt painted beside Asphalt keeps the rest Asphalt");
        CHECK(afterLava == afterDirt, "Lava painted away from Asphalt is Lava");
        // Saved, its ISOM has Asphalt's own values (past the game's shapes); opened again, it is Asphalt to paint beside.
        const fs::path saved = fs::path(argv[3]) / "asphalt.scx";
        CHECK(a.save(saved, err), "the map with Asphalt saves");
        Bytes raw;
        int own = 0, total = 0;
        const Chk savedChk = readMapFile(saved, raw, err) ? Chk::parse(raw) : Chk();
        if (const Section* isom = savedChk.find("ISOM"))
                for (size_t i = 0; i + 1 < isom->data.size(); i += 2) {
                    const int shape = (isom->data[i] | isom->data[i + 1] << 8) >> 4;
                    own += shape >= 125 && shape < 125 + 30, ++total;
                }
        Editor b(data);
        CHECK(b.open(saved, err) && b.canPaintTerrain(), "the map with Asphalt's own ISOM values opens, and its terrain can be painted");
        const int reopened = count(b);
        b.paintBrush(cx - 300, cy, 2, Brush{Brush::Diamond, 3.0f});  // Dirt over its west edge
        const int reopenedDirt = count(b);
        Bytes again;
        int lavaAfter = 0;
        const Chk againChk = b.save(fs::path(argv[3]) / "asphalt2.scx", err) && readMapFile(fs::path(argv[3]) / "asphalt2.scx", again, err)
                                 ? Chk::parse(again)
                                 : Chk();
        if (const Section* isom = againChk.find("ISOM"))
                for (size_t i = 0; i + 1 < isom->data.size(); i += 2) lavaAfter += ((isom->data[i] | isom->data[i + 1] << 8) >> 4) == 3;
        std::printf("      saved ISOM: %d of %d values Asphalt's own; opened again: %d Asphalt tiles, %d after Dirt beside it; Lava "
                    "values after saving again: %d\n", own, total, reopened, reopenedDirt, lavaAfter);
        CHECK(own > 40, "the saved ISOM has Asphalt's own values");
        CHECK(reopened == afterLava && reopenedDirt > reopened / 2 && reopenedDirt < reopened, "opened again, Asphalt stays Asphalt beside new Dirt");
        // Replace: Asphalt with Lava (all), and Lava with Asphalt in a box: the ISOM terrain changes (Asphalt is a terrain of
        // its own). The tiles left are the map's own Asphalt pieces, placed over other terrain.
        auto corners = [&](const Editor& x, uint16_t t) {
            int n = 0;
            for (int y = 0; y <= x.height(); ++y)
                for (int c = (y + 1) & 1; c * 2 <= x.width(); c += 2) n += x.terrainAt(c * 64, y * 32) == t;
            return n;
        };
        Editor o(data);
        const int mapOwn = o.open(argv[2], err) ? count(o) : 0;
        const Rect box{cx - 900, cy - 400, cx + 900, cy + 1100};
        const int toLava = b.replaceTerrain(asphalt->id, 3);
        const int noneLeft = count(b), cornersLeft = corners(b, asphalt->id);
        const int toAsphalt = b.replaceTerrain(3, asphalt->id, &box);  // (in a box: not all the map's lava)
        std::printf("      Replace: %d corners Asphalt to Lava (%d Asphalt corners, %d Asphalt tiles left, the map's own %d), %d corners Lava to "
                    "Asphalt (%d Asphalt tiles)\n", toLava, cornersLeft, noneLeft, mapOwn, toAsphalt, count(b));
        CHECK(toLava > 0 && cornersLeft == 0 && noneLeft <= mapOwn, "Replace makes Asphalt Lava");
        CHECK(toAsphalt > 0 && corners(b, asphalt->id) >= toAsphalt && count(b) > noneLeft + toAsphalt, "Replace makes Lava Asphalt");
        // Lava painted over Asphalt is Lava; Replace Asphalt with Dirt keeps the real Lava; Ctrl+click on Asphalt picks it.
        {
            Editor e(data);
            e.open(argv[2], err);
            const auto tt = tileGroupTerrains(ts);
            auto lavaTiles = [&](const Editor& x) {
                int n = 0;
                for (uint16_t v : readTerrain(x.chk(), "TILE").tiles) n += (v >> 4) < tt.size() && (tt[v >> 4][0] == 3 || tt[v >> 4][1] == 3) && !mine.count(v);
                return n;
            };
            e.paintBrush(cx, cy, 2, Brush{Brush::Diamond, 20.0f});
            e.paintBrush(cx, cy, asphalt->id, Brush{Brush::Diamond, 4.0f});
            int ax = -1, ay = -1;  // (an Asphalt tile's pixel)
            const TerrainLayer at = readTerrain(e.chk(), "TILE");
            for (size_t k = 0; k < at.tiles.size() && ax < 0; ++k)
                if (mine.count(at.tiles[k])) ax = int(k % at.width) * 32 + 16, ay = int(k / at.width) * 32 + 16;
            CHECK(ax >= 0 && e.paletteTerrainAt(ax, ay) == asphalt->id, "Ctrl+click on Asphalt picks Asphalt (not Lava)");
            {  // A tile placed in Rectangle mode inside Asphalt: the Asphalt brush over it gives Asphalt's piece again (GitHub #143).
                Editor g(data);
                g.open(argv[2], err);
                g.paintBrush(cx, cy, 2, Brush{Brush::Diamond, 20.0f});
                g.paintBrush(cx, cy, asphalt->id, Brush{Brush::Diamond, 4.0f});
                const int tx = cx / 32, ty = cy / 32;
                const uint16_t was = readTerrain(g.chk(), "TILE").tiles[size_t(ty) * g.width() + tx];
                g.placeTileValues({{tx, ty, 0}});
                const uint16_t placed = readTerrain(g.chk(), "TILE").tiles[size_t(ty) * g.width() + tx];
                g.paintBrush(tx * 32 + 16, ty * 32 + 16, asphalt->id, Brush{Brush::Diamond, 1.0f});
                const uint16_t after = readTerrain(g.chk(), "TILE").tiles[size_t(ty) * g.width() + tx];
                std::printf("      placed tile in Asphalt: %u -> %u, after the brush %u\n", unsigned(was), unsigned(placed), unsigned(after));
                CHECK(mine.count(was) && placed == 0 && mine.count(after), "the Asphalt brush over a placed tile in Asphalt gives Asphalt's piece");
            }
            const int asphaltBefore = count(e), lavaBefore = lavaTiles(e);
            e.paintBrush(cx, cy, 3, Brush{Brush::Diamond, 2.0f});  // Lava over its middle
            std::printf("      Lava over Asphalt: Asphalt tiles %d -> %d, Lava tiles %d -> %d\n", asphaltBefore, count(e), lavaBefore, lavaTiles(e));
            CHECK(count(e) < asphaltBefore && lavaTiles(e) > lavaBefore, "Lava painted over Asphalt is Lava");
            // Replace Asphalt with Dirt (all the map): the painted Asphalt goes, the map's own (placed on Dirt) stays, and the
            // map's real Lava stays (a fresh copy: Asphalt away from any Lava).
            Editor f(data);
            f.open(argv[2], err);
            const int own = count(f), lavaOwn = lavaTiles(f);
            f.paintBrush(cx, cy, 2, Brush{Brush::Diamond, 20.0f});
            const int lavaDirt = lavaTiles(f), ownLeft = count(f);  // (the map's own Asphalt after the Dirt stroke)
            f.paintBrush(cx, cy, asphalt->id, Brush{Brush::Diamond, 4.0f});
            const int painted2 = count(f);
            const int replaced = f.replaceTerrain(asphalt->id, 2);
            std::printf("      Replace Asphalt with Dirt: %d corners; Asphalt tiles %d (the map's own %d, painted %d), Lava tiles %d -> %d (the map's %d)\n",
                        replaced, count(f), own, painted2 - own, lavaDirt, lavaTiles(f), lavaOwn);
            CHECK(replaced > 0 && count(f) == ownLeft && lavaTiles(f) == lavaDirt, "Replace Asphalt with Dirt takes the painted Asphalt and keeps the real Lava");
        }
    }

    {
        // The mod's height advantage (Cosmonarchy-GPTP get_cliff_advantage): a tile of high ground is higher than one of
        // low ground; a ground unit's ground weapon reaches 32 px further per level, an air unit's does not.
        Editor h(data);
        h.open(argv[2], err);
        const int cx = h.width() * 16, cy = h.height() * 16;
        const IsomTerrainTable* tt = IsomTerrainTable::forEra(h.era());
        auto named = [&](const char* n) {
            for (uint16_t i = 1; tt && i <= tt->terrainCount(); ++i)
                if (tt->isTerrain(i) && (std::string(tt->terrainName(i)) == n || std::string(tt->terrainName(i)).rfind(std::string(n) + " (", 0) == 0))
                    return i;  // (in a mod's table a game terrain is "X (its ground)")
            return uint16_t(0);
        };
        const uint16_t dirt = named("Dirt"), highDirt = named(h.era() == 6 ? "High Snow" : h.era() == 1 ? "High Platform" : h.era() == 2 ? "Floor" : "High Dirt");
        h.paintBrush(cx, cy, h.era() == 6 ? named("Snow") : h.era() == 1 ? named("Platform") : h.era() == 2 ? named("Substructure") : dirt, Brush{Brush::Diamond, 12.0f});  // (the low ground)
        const uint16_t low = readTerrain(h.chk(), "MTXM").tiles[size_t(cy / 32) * h.width() + cx / 32];
        h.paintBrush(cx, cy, highDirt, Brush{Brush::Diamond, 6.0f});  // (the high ground)
        const uint16_t high = readTerrain(h.chk(), "MTXM").tiles[size_t(cy / 32) * h.width() + cx / 32];
        const int hl = cmbw::tileHeight(h.tileset(), low), hh = cmbw::tileHeight(h.tileset(), high);
        int ground = -1, flyer = -1;  // (a mod unit past the game's 228 with a ranged ground weapon, and an air unit)
        for (uint16_t u = 229; u < 3000 && (ground < 0 || flyer < 0); ++u) {
            cmbw::UnitRanges r;
            if (!cmbw::unitRanges(data, u, r)) continue;
            if (ground < 0 && r.cliff && r.ground > 64) ground = u;
            if (flyer < 0 && r.flyer && r.ground > 64) flyer = u;
        }
        cmbw::UnitRanges g, f;
        const bool got = ground >= 0 && flyer >= 0 && cmbw::unitRanges(data, uint16_t(ground), g) && cmbw::unitRanges(data, uint16_t(flyer), f);
        std::printf("      heights: low ground %d, high ground %d; unit %d: %d px -> %d px on high ground; air unit %d: %d px -> %d px\n", hl, hh, ground,
                    g.ground, cmbw::cliffRange(g.ground, hh, g.cliff), flyer, f.ground, cmbw::cliffRange(f.ground, hh, f.cliff));
        CHECK(hh > hl, "high ground's tiles are higher than low ground's (the mod's tile height)");
        CHECK(got && cmbw::cliffRange(g.ground, hh, g.cliff) == g.ground + 32 * hh && hh > 0,
              "a ground unit past the game's units reaches 32 px further per level of its ground");
        CHECK(got && cmbw::cliffRange(f.ground, hh, f.cliff) == f.ground, "an air unit gets no height advantage");
    }

    {  // The mod opens no Remastered map (feedback #300): each save and export with its data has the version and the strings
        // of the 1.16.1 game, also one that sets nothing, and each section that the mod's own maps have, in the same size.
        Bytes raw;
        Chk c = ed.chk();
        c.set("VER ", Bytes{206, 0});
        StringTable s = StringTable::read(c);
        s.setExtended(true);
        s.write(c);
        Editor from(data);
        bool ok = c.find("STRx") && from.openChk(c, err);
        const fs::path file = fs::path(argv[3]) / "from_remastered.scx";
        const auto opens = [&](const Chk& k) {
            bool good = k.find("VER ") && k.find("VER ")->data == Bytes{205, 0} && k.find("STR ") && !k.find("STRx");
            const size_t tiles = size_t(from.width()) * size_t(from.height());
            for (const auto& [name, size] : std::vector<std::pair<SectionName, size_t>>{
                     {"VCOD", 1040}, {"OWNR", 12}, {"SIDE", 12}, {"COLR", 8}, {"ERA ", 2}, {"DIM ", 4}, {"MTXM", tiles * 2}, {"MASK", tiles}, {"PUNI", 5700},
                     {"UNIx", 4168}, {"PUPx", 2318}, {"UPGx", 794}, {"PTEx", 1672}, {"TECx", 396}, {"MRGN", 5100}, {"SPRP", 4}, {"FORC", 20}, {"UPRP", 1280}})
                if (const Section* x = k.find(name); !x || x->data.size() != size) good = false, std::printf("      %s is missing or has another size\n", name.str().c_str());
            for (const SectionName name : {SectionName("UNIT"), SectionName("THG2"), SectionName("TRIG")}) good = good && k.find(name);
            return good;
        };
        CHECK(ok && from.save(file, err) && readMapChk(file, raw, err) && opens(Chk::parse(raw)), ("a Remastered map saved with the mod's data is a map that the mod opens " + err).c_str());
        CHECK(ok && from.exportFlattened(file, err) && readMapChk(file, raw, err) && opens(Chk::parse(raw)), ("and its export " + err).c_str());
        int made = 0;
        for (uint16_t era = 0; era < 8; ++era) {
            Editor fresh(data);
            made += fresh.newMap(uint16_t(from.width()), uint16_t(from.height()), era, 2, err) && fresh.save(file, err) && readMapChk(file, raw, err) && opens(Chk::parse(raw));
        }
        CHECK(made == 8, ("and a new map of each tileset " + err).c_str());
    }

    // An Askosi player (race 69: the mod's lobby and AI read it) is saved and opened again.
    Editor::Player p = ed.player(0);
    p.race = Editor::Race(69);
    ed.setPlayer(0, p);
    const fs::path saved = fs::path(argv[3]) / "askosi.scx";
    const bool savedOk = ed.save(saved, err);
    if (!savedOk) std::printf("      (%s)\n", err.c_str());
    CHECK(savedOk, "the map with an Askosi player saves");
    Editor reopened(data);
    CHECK(reopened.open(saved, err) && int(reopened.player(0).race) == 69, "player 1 is Askosi after the map opens again");
    CHECK(readTerrain(reopened.chk(), "TILE").tiles == readTerrain(ed.chk(), "TILE").tiles, "the brush's mod tiles are saved");

    // CRIG word lists: the words the mod takes, and a line with them reads and writes the same.
    const auto& races = cmbw::crigWordChoices("set_race", "race");
    CHECK(std::find(races.begin(), races.end(), "askosi") != races.end(), "set_race's race words have askosi");
    CHECK(!cmbw::crigWordChoices("set_faction", "faction").empty() && !cmbw::crigWordChoices("spawn", "type").empty(),
          "set_faction's factions and spawn's types are lists");
    CHECK(cmbw::crigWordChoices("kill", "area").empty(), "an argument that is not a word has no word list");
    {
        // The arguments that are a variable's name (MOD-126: its list).
        auto names = [](const char* text, size_t k) {
            const cmbw::CrigLine l = cmbw::parseCrigLine(text);
            return l.command && cmbw::crigNamesVariable(*l.command, k);
        };
        CHECK(names("var gold = 1", 0) && names("condition var gold >= 1", 0) && names("format label \"{}\" $gold", 0) && names("print_var gold", 0) &&
                  names("bank_link_var save gold 0", 1) && names("campaign_link_var gold 0", 0),
              "var, format, print_var and the links have the name of a variable");
        CHECK(!names("bank_link_var save gold 0", 0) && !names("timer round = 5s", 0) && !names("bank_clear save", 0) && !names("var gold = 1", 2),
              "a bank's and a timer's name, and a value, are not a variable's name");
        CHECK(cmbw::crigVariableName(" $my score! ") == "my_score" && cmbw::crigVariableName("wave.1") == "wave.1" && cmbw::crigVariableName(" $ ").empty(),
              "a typed text gives the name of a variable");
    }
    const cmbw::CrigLine line = cmbw::parseCrigLine("set_race 1 askosi");
    CHECK(line.command && line.command->names.front() == "set_race" && line.values.size() == 2 && line.values[1] == "askosi",
          "set_race 1 askosi reads as set_race, player 1, askosi");
    CHECK(cmbw::crigLineText(line) == "set_race 1 askosi", "set_race 1 askosi writes the same");
    {
        // CRIGs as condition and action rows: the map's triggers give the same TRIG back; a new command condition in a
        // trigger with no commands makes a Comment of its own at the top, which reads back as that condition's row.
        Bytes raw;
        const Chk chk = readMapFile(argv[2], raw, err) ? Chk::parse(raw) : Chk();
        const ClassicTriggers t = readClassicTriggers(chk);
        const StringTable strings = StringTable::read(chk);
        const ClassicTriggers rows = cmbw::crigCollapse(t, strings);
        StringTable after = strings;
        int n = 0;
        for (const ClassicTrigger& tr : rows.triggers)
            for (int i = 0; i < tr.actionCount(); ++i) n += tr.actions[size_t(i)].type == kClassicCrigType;
        std::printf("      %d command rows in the map's triggers\n", n);
        CHECK(encodeClassicTriggers(cmbw::crigExpand(rows, after)) == encodeClassicTriggers(t) && after.size() == strings.size(),
              "the map's triggers as command rows give the same TRIG back");
        ClassicTriggers one;
        one.triggers.push_back(ClassicTrigger::make());  // (Always)
        ClassicCondition c;
        c.type = kClassicCrigType;
        auto line2 = std::make_shared<ClassicCrig>();
        line2->line = "condition var ready == true";
        c.crig.p = line2;
        one.triggers[0].addCondition(c);
        StringTable s2;
        const ClassicTriggers written = cmbw::crigExpand(one, s2);
        const ClassicAction& first = written.triggers[0].actions[0];
        CHECK(first.type == 47 && s2.get(first.text) == "condition var ready == true" && written.triggers[0].conditionCount() == 1,
              "a new command condition is a Comment of its own at the top");
        const ClassicTriggers back = cmbw::crigCollapse(written, s2);
        CHECK(back.triggers[0].conditionCount() == 2 && back.triggers[0].conditions[1].type == kClassicCrigType &&
                  back.triggers[0].conditions[1].crig->line == "condition var ready == true" && back.triggers[0].actionCount() == 0,
              "that Comment reads back as the condition's row");
        // A command row turned off: a turned-off Comment of its own (a Comment's line cannot be off alone).
        ClassicTriggers two;
        two.triggers.push_back(ClassicTrigger::make());
        for (const char* l : {"set_race 1 askosi", "set_race 2 zerg"}) {
            ClassicAction a;
            a.type = kClassicCrigType;
            auto r = std::make_shared<ClassicCrig>();
            r->line = l;
            a.crig.p = r;
            two.triggers[0].addAction(a);
        }
        two.triggers[0].actions[1].flags = 2;
        StringTable s3;
        const ClassicTriggers off = cmbw::crigExpand(two, s3);
        CHECK(off.triggers[0].actionCount() == 2 && s3.get(off.triggers[0].actions[0].text) == "set_race 1 askosi" &&
                  !(off.triggers[0].actions[0].flags & 2) && s3.get(off.triggers[0].actions[1].text) == "set_race 2 zerg" &&
                  (off.triggers[0].actions[1].flags & 2),
              "a command row turned off is a turned-off Comment of its own");
        // Rows moved: the Comment's lines in the rows' order. Rows of another depth: a Comment of their own.
        auto crigAction = [](const char* l, int group, int index, uint8_t depth) {
            ClassicAction a;
            a.type = kClassicCrigType, a.depth = depth;
            auto r = std::make_shared<ClassicCrig>();
            r->line = l, r->group = group, r->index = index;
            a.crig.p = r;
            return a;
        };
        ClassicTriggers moved;
        moved.triggers.push_back(ClassicTrigger::make());
        moved.triggers[0].addAction(crigAction("set_race 3 protoss", 0, 2, 0));  // (C, moved up)
        moved.triggers[0].addAction(crigAction("set_race 1 askosi", 0, 0, 0));
        moved.triggers[0].addAction(crigAction("set_race 2 zerg", 0, 1, 0));
        StringTable s4;
        const ClassicTriggers mv = cmbw::crigExpand(moved, s4);
        CHECK(mv.triggers[0].actionCount() == 1 && s4.get(mv.triggers[0].actions[0].text) == "set_race 3 protoss\r\nset_race 1 askosi\r\nset_race 2 zerg",
              "moved command rows are written in their new order");
        ClassicTriggers deep = moved;
        deep.triggers[0].actions[2].depth = 1;
        StringTable s5;
        const ClassicTriggers dp = cmbw::crigExpand(deep, s5);
        CHECK(dp.triggers[0].actionCount() == 2 && dp.triggers[0].actions[1].depth == 1, "command rows of another depth are a Comment of their own");
        // 64 actions and a new command condition: a new Comment would make 65 (the page does not set the triggers).
        ClassicTriggers full;
        full.triggers.push_back(ClassicTrigger::make());
        for (int i = 0; i < 64; ++i) full.triggers[0].addAction(makeClassicAction(4));  // (Wait)
        ClassicCondition cc;
        cc.type = kClassicCrigType;
        auto cl = std::make_shared<ClassicCrig>();
        cl->line = "condition var ready == true";
        cc.crig.p = cl;
        full.triggers[0].addCondition(cc);
        CHECK(!cmbw::crigFits(full, StringTable{}) && cmbw::crigFits(moved, StringTable{}), "a trigger that would need 65 actions does not fit");
        // A Comment of 70 commands (a setup trigger): 70 rows, one Comment again when written; a row more fits too.
        StringTable s6;
        std::string many;
        for (int i = 0; i < 70; ++i) many += (i ? "\r\n" : "") + std::string("var v") + std::to_string(i) + " = false";
        ClassicTriggers big;
        big.triggers.push_back(ClassicTrigger::make());
        ClassicAction note = makeClassicAction(47);
        note.text = s6.add(many);
        big.triggers[0].addAction(note);
        big.triggers[0].addAction(makeClassicAction(4));
        const ClassicTriggers bigRows = cmbw::crigCollapse(big, s6);
        ClassicTrigger grown = bigRows.triggers[0];
        ClassicAction wait = makeClassicAction(4);
        CHECK(grown.actionCount() == 71 && grown.actions[69].type == kClassicCrigType && cmbw::crigActionCount(grown) == 2 &&
                  grown.addAction(wait) && grown.actionCount() == 72 && cmbw::crigActionCount(grown) == 3,
              "a Comment of 70 commands is 70 rows (2 actions written), and an action can be added");
        StringTable s7 = s6;
        CHECK(cmbw::crigFits(bigRows, s6) && encodeClassicTriggers(cmbw::crigExpand(bigRows, s7)) == encodeClassicTriggers(big),
              "70 command rows are written back as the same Comment");
        grown.removeAction(71);
        CHECK(grown == bigRows.triggers[0], "a trigger of more than 64 rows is the same again after an add and a remove");
        // Its command rows replaced by 70 Waits: 71 rows and no command rows, which the map cannot hold.
        ClassicTriggers plain = bigRows;
        for (int i = 0; i < 70; ++i) plain.triggers[0].addAction(makeClassicAction(4), 0);
        for (int i = 0; i < 70; ++i) plain.triggers[0].removeAction(70);
        CHECK(plain.triggers[0].actionCount() == 71 && !cmbw::crigFits(plain, s6), "71 rows without command rows do not fit");
    }

    {
        // The Town Center Marker (UnitType::blocksNothing) goes on top of a building; another building does not.
        Editor pe(data);
        CHECK(pe.open(argv[2], err), "the Cosmonarchy map opens again");
        int marker = -1;
        for (size_t i = 0; i < pe.unitTypes().size(); ++i)
            if (pe.unitTypes()[uint16_t(i)].blocksNothing && pe.unitTypes()[uint16_t(i)].name.find("Town Center") != std::string::npos) marker = int(i);
        const PlaceResult b = pe.placeUnit(106, 0, pe.width() * 16, pe.height() * 16);  // (a Terran Ministry, moved to where it fits)
        const PlaceResult m = marker >= 0 && b.placed ? pe.placeUnit(uint16_t(marker), 0, b.unit.x, b.unit.y, false) : PlaceResult{};
        const PlaceResult o = b.placed ? pe.placeUnit(106, 0, b.unit.x, b.unit.y, false) : PlaceResult{};
        CHECK(marker >= 0 && b.placed && m.placed && !o.placed, "a Town Center Marker goes on top of a building (a building does not)");
        // It keeps the resource distance as a town hall, both ways, though the mod's data has no resource depot flag for it.
        CHECK(marker == 192 && pe.unitTypes()[192].townHall() && !pe.unitTypes()[192].is(UnitFlag::ResourceDepot) &&
                  pe.unitTypes()[106].townHall() && !pe.unitTypes()[109].townHall(),
              "the Town Center Marker (192) counts as a town hall for the resource distance only by StarDraft's rule");
        {
            PlacementContext ctx;  // (no terrain: only the units and the distance count)
            std::vector<Unit> units(1);
            ctx.mapWidth = ctx.mapHeight = 64, ctx.types = &pe.unitTypes(), ctx.units = &units;
            auto near = [&](uint16_t there, uint16_t placed, int dy, bool distance) {
                units[0].type = there, units[0].x = units[0].y = 1024;
                Unit u;
                u.type = placed, u.x = 1024, u.y = uint16_t(1024 + dy);
                ctx.resourceDistance = distance;
                return !placementOk(ctx, u);
            };
            // (the boxes are 96 and 32 pixels high: 64 between the centers when they touch, and 3 tiles more)
            CHECK(near(176, 192, 159, true) && !near(176, 192, 160, true) && near(192, 176, -159, true) && !near(192, 176, -160, true),
                  "a Town Center Marker and minerals keep 3 tiles between them, whichever is placed");
            CHECK(!near(176, 192, 100, false) && !near(106, 192, 0, true) && !near(192, 106, 0, true),
                  "no distance with the option off, and a marker and a town hall still go on each other");
        }
        // (the palette: a unit whose name ends as a standard unit's is not that unit: Crashed Minotaur, Volatile Egg)
        auto section = [&](const char* name) {
            const auto id = pe.unitTypes().findByName(name);
            return id ? pe.unitTypes()[*id].paletteSection : std::string();
        };
        CHECK(section("Terran Minotaur") == "Terran \xC2\xB7 Air units" && section("Crashed Minotaur") == "Terran \xC2\xB7 Special units" &&
                  section("Volatile Egg") == "Zerg \xC2\xB7 Special units",
              "the unit palette: Crashed Minotaur and Volatile Egg are special units, not the Minotaur and the Egg");
        bool faction = false;
        for (size_t i = 0; i < pe.unitTypes().size(); ++i) faction = faction || pe.unitTypes()[uint16_t(i)].paletteSection == "Terran - Hecaton Coalition \xC2\xB7 Ground units";
        CHECK(faction && section("Zerg Rakzilisk") == "Zerg \xC2\xB7 Ground units" &&
                  section("Goliath Turret") == "Subunits",
              "the unit palette: a faction (unitnames.tbl part 2) has its own sections, a subunit (units.dat) is in Subunits");
    }

    {
        // The mod's player colors: 111 by number (its tunit.pcx rows, named as Cosmonarchy-GPTP names them); a color past
        // the game's 12 goes into COLR (the 1.16.1 game reads COLR only), and the player's units take that row's ramp.
        Editor pe(data);
        CHECK(pe.open(argv[2], err), "the Cosmonarchy map opens for its colors");
        std::vector<Editor::Player> players;
        std::vector<Editor::Force> forces;
        for (int p = 0; p < 8; ++p) players.push_back(pe.player(p));
        for (int f = 0; f < 4; ++f) forces.push_back(pe.force(f));
        players[0].color = {Editor::PlayerColor::Id, 30, 0};  // (Pumpkin)
        pe.setPlayersAndForces(players, forces);
        const Section* colr = pe.chk().find("COLR");
        UnitSprites& us = pe.unitSprites();
        {  // MOD-130: each unit of the mod shows something: its picture, or the box with a question mark (one frame, no script)
            GameData plain;
            std::string perr;
            UnitSprites game;
            int none = 0, bad = 0, gameNone = 0;
            for (size_t u = 0; u < pe.unitTypes().size(); ++u) {
                const int image = us.imageFor(uint16_t(u));
                if (!us.isNoPicture(image)) continue;
                ++none;
                bool flip = true;
                const Grp* g = us.grp(image);
                const Sprite* s = us.unitSprite(uint16_t(u), 0, pe.tileset());
                bad += !g || g->frames.size() != 1 || us.defaultFrame(uint16_t(u), image, flip) != 0 || flip || !s || s->width != g->width || !s->rgba[3];
            }
            const bool opened = cmbw::openGame(plain, argv[1], perr) && game.load(plain, perr);
            for (int u = 0; opened && u < 228; ++u) gameNone += game.isNoPicture(game.imageFor(uint16_t(u)));
            std::printf("      %d units of the mod have no picture; %d of the game\n", none, gameNone);
            CHECK(!bad, "a unit without a picture shows the box with a question mark");
            CHECK(opened && gameNone == 0, "every unit of the game has its own picture");
        }
        std::printf("      colors: %d, 30 is %s (#%06X), COLR[0] %d\n", pe.colorCount(), pe.colorName(30).c_str(), unsigned(pe.colorRgb(30)),
                    colr && !colr->data.empty() ? colr->data[0] : -1);
        CHECK(pe.colorCount() == 111 && pe.colorName(30) == "Pumpkin" && colr && colr->data[0] == 30, "a mod color by number goes into COLR");
        CHECK(us.colorRowCount() >= 111 && us.remap(8, 0) == us.remapRow(8, 30) && us.remap(8, 1) == us.remapRow(8, pe.player(1).color.id),
              "a player's units take its color's row of the mod's tunit.pcx");
        const int marine = us.imageFor(0), ghost = us.imageFor(1), tank = us.subunitImage(5);
        CHECK(us.setUnitSprites({{0, 200}, {5, 200}}) && us.imageFor(0) == us.imageForSprite(200) && us.imageFor(0) != marine && us.imageFor(1) == ghost &&
                  us.imageFor(5) == us.imageFor(0) && us.subunitImage(5) == tank && !us.setUnitSprites({{0, 200}, {5, 200}}),
              "a unit type with another sprite has its image; the others and the turret stay");
        CHECK(us.setUnitSprites({}) && us.imageFor(0) == marine, "and its own again");
    }

    {
        // The establishing shot as the mod's example file has it (scenario setup page, pastebin k14M3iDt): each page's
        // display time, picture and font before its place; read and written back the same.
        const std::string example =
            "</FADESPEED 100>\r\n\r\n</COMMENT ####>\r\n</DISPLAYTIME 6500>\r\n</BACKGROUND est\\blank.pcx>\r\n</FONTCOLOR est\\tfont.pcx>\r\n"
            "</SCREENCENTER>\r\nNever truly awake.\r\n</PAGE>\r\n\r\n</COMMENT image credit>\r\n</DISPLAYTIME 6500>\r\n</BACKGROUND est\\m4.pcx>\r\n"
            "</FONTCOLOR est\\tfont.pcx>\r\n</SCREENLOWERLEFT>\r\nLONGEST NIGHT\r\n\r\nHecaton command post, Concatenoi IV\r\nPhase two of Operation Stardance\r\n</PAGE>";
        const auto shot = cmbw::parseEstablishingShot(example);
        CHECK(shot.fadeMs == 100 && shot.pages.size() == 2 && shot.pages[0].background == "est\\blank.pcx" && shot.pages[1].background == "est\\m4.pcx" &&
                  shot.pages[1].displayMs == 6500 && shot.pages[1].font == "est\\tfont.pcx" && shot.pages[1].place == "SCREENLOWERLEFT" &&
                  shot.pages[1].lines.size() == 4 && shot.pages[1].lines[0] == "LONGEST NIGHT" && shot.pages[1].comments.size() == 1,
              "the mod's example establishing shot: two pages, each with its own picture, font and display time");
        const std::string again = cmbw::establishingShotText(shot);
        CHECK(cmbw::establishingShotText(cmbw::parseEstablishingShot(again)) == again && again.find("DISPLAYTIME 6500>\r\n</BACKGROUND est\\m4.pcx") != std::string::npos,
              "an establishing shot is written back as it was read");
    }
    {  // A location's new name goes into the CRIG lines that use it (one undo step), not into other words or plain text
        CHECK(cmbw::crigRenameLocation("move_unit \"Old Zone\" * 13 men 10 true\r\nkill \"old zone\" 1 men 5 false\r\nThe Old Zone is safe", "Old Zone", "North Gate") ==
                  "move_unit \"North Gate\" * 13 men 10 true\r\nkill \"North Gate\" 1 men 5 false\r\nThe Old Zone is safe",
              "a renamed location: its CRIG lines (any case, quoted) take the new name; a note keeps the old one");
        CHECK(cmbw::crigRenameLocation("  condition local_camera   Base  visible\nexit_if camera Base\nkill Base 1 men 5 false", "Base", "Gate") ==
                  "  condition local_camera   Gate  visible\nexit_if camera Gate\nkill Gate 1 men 5 false",
              "a renamed location: only its words change (an alias, the spaces kept), also in the condition after exit_if");
        CHECK(cmbw::crigRenameLocation("kill Base 1 men 5 false", "Base", "Gate \"A\"") == "kill Base 1 men 5 false" &&
                  cmbw::crigRenameLocation("kill Base 1 men 5 false", "Base", "North\tGate") == "kill \"North\tGate\" 1 men 5 false",
              "a renamed location: a new name with a quote leaves the lines; one with a tab is quoted");
        CHECK(cmbw::crigLineUsesLocation("kill \"Old Zone\" 1 men 5 false", "old zone") && cmbw::crigLineUsesLocation("exit_if camera Base", "Base") &&
                  cmbw::crigLineUsesLocation("set_start_location 1 Base", "base") && !cmbw::crigLineUsesLocation("set_start_location 1 (32 64)", "Base") &&
                  !cmbw::crigLineUsesLocation("The Base is safe", "Base") && !cmbw::crigLineUsesLocation("kill Base 1 men 5 false", "Gate"),
              "a CRIG line uses a location as an area or a position (any case, quoted), not in a note (TRG-139)");
        CHECK(cmbw::crigLineUsesUnitType("kill Base 1 37 5 false", 37) && !cmbw::crigLineUsesUnitType("kill Base 1 37 5 false", 5) &&
                  !cmbw::crigLineUsesUnitType("kill Base 1 men 37 false", 37),
              "a CRIG line uses a unit type by its number in a unit argument, not as an amount (TRG-139)");
        Editor ed(data);
        std::string e;
        if (ed.open(argv[2], e)) {
            const int loc = ed.createLocation({64, 64, 192, 192}, false, 3, "Old Zone");
            StringTable strings = ed.strings();
            ClassicTrigger t;
            ClassicAction c;
            c.type = 47, c.text = uint32_t(strings.add("move_unit \"Old Zone\" * 13 men 10 true"));
            t.actions[0] = c;
            ed.addClassicTrigger(t, -1, &strings);
            auto comment = [&] { return ed.strings().get(ed.classicTriggers().triggers.back().actions[0].text); };
            ed.renameLocation(loc, "North Gate");
            const bool renamed = comment() == "move_unit \"North Gate\" * 13 men 10 true" && ed.locationName(loc) == "North Gate";
            ed.undo();
            CHECK(renamed && comment() == "move_unit \"Old Zone\" * 13 men 10 true" && ed.locationName(loc) == "Old Zone",
                  "Rename location changes the CRIG line that uses the location, and one undo takes both back");
            const int twin = ed.createLocation({256, 256, 320, 320}, false, 3, "Old Zone");
            ed.renameLocation(loc, "North Gate");
            CHECK(comment() == "move_unit \"Old Zone\" * 13 men 10 true" && twin >= 0,
                  "Rename location leaves the CRIG lines when another location has the old name (either could be the one)");
        }
    }
    {  // A map that opens shows that it is a Cosmonarchy map (cmbw::mapSigns): the mod's maps, and none of the game's.
        // With the Remastered install: as the editor asks, with the map's tileset in Remastered (its newer tiles are not
        // the mod's).
        namespace fs = std::filesystem;
        GameData remastered;
        const bool withRemastered = argc > 4 && remastered.open(argv[4], err);
        auto scan = [&](const fs::path& folder, bool mod, size_t& maps, size_t& wrong) {
            std::error_code ec;
            for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                const fs::path p = it->path();
                if (p.extension() != ".scx" && p.extension() != ".scm") continue;
                // (the mod's maps copied there, and downloaded maps: the game's own folders only)
                if (!mod && (p.string().find("CMBW") != std::string::npos || p.string().find("download") != std::string::npos)) continue;
                Bytes raw;
                std::string e;
                if (!readMapChk(p, raw, e)) continue;
                const Chk chk = Chk::parse(raw);
                Bytes cv5;
                if (const Section* era = chk.find("ERA "); withRemastered && era && era->data.size() >= 2)
                    remastered.readFile(std::string("TileSet\\") + tilesetName(uint16_t(era->data[0] & 7)) + ".cv5", cv5, e);
                const cmbw::MapSigns s = cmbw::mapSigns(chk, cv5.empty() ? nullptr : &cv5);
                ++maps;
                if (s.any() != mod) {
                    if (++wrong <= 8)
                        std::printf("  %s %s: units %zu, sprites %zu, tiles %zu, CRIG lines %zu\n", mod ? "missed" : "wrongly found", p.lexically_relative(folder).string().c_str(),
                                    s.modUnits, s.modSprites, s.modTiles, s.crigLines);
                }
            }
        };
        size_t maps = 0, missed = 0;
        const fs::path install(argv[1]);
        for (const fs::path& f : {install / "Maps", install.parent_path() / "Starcraft" / "Maps"}) scan(f, true, maps, missed);
        std::printf("mapSigns: %zu of %zu Cosmonarchy maps found\n", maps - missed, maps);
        // (the others have only what StarCraft has: nothing in the file tells; 26 of 425 in December 2026. The mod's folder tells.)
        CHECK(maps && missed * 10 <= maps, "at least 90% of the mod's maps show that they are Cosmonarchy maps");
        if (argc > 4) {
            size_t game = 0, wrong = 0;
            scan(fs::path(argv[4]) / "Maps", false, game, wrong);
            std::printf("mapSigns: %zu of %zu game maps wrongly found\n", wrong, game);
            CHECK(game && !wrong, "none of the game's own maps looks like a Cosmonarchy map");
        }
    }
    {  // The trigger pages' AI scripts on a computer with only the mod: the 1.16.1 MPQs have the names, the mod's texts do not.
        GameData game;
        const bool opened = cmbw::openGame(game, argv[1], err);
        const std::vector<ClassicAiScript> scripts = opened ? loadClassicAiScripts(game) : std::vector<ClassicAiScript>();
        const auto is = [&](const char* id, const char* name) {
            return std::any_of(scripts.begin(), scripts.end(), [&](const ClassicAiScript& s) { return classicFourCC(s.id) == id && s.name == name && s.location; });
        };
        CHECK(is("EnBk", "Enter Closest Bunker") && is("TMCu", "Terran Custom Level"), "the game's AI scripts have their names without Remastered");
    }
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
