// The command table (stardraft/commands.h): shortcuts read, commands found and run by id, enabled and checked, the
// commands of a menu in order; the keymap (two-key shortcuts, the user's changes, conflicts, fixed keys). Needs no game
// data.
//
// usage: commands_test

#include <cstdio>
#include <string>

#include "stardraft/commands.h"

using namespace stardraft;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL ", what.c_str());
    if (!ok) ++failures;
}

bool chord(const char* text, bool ctrl, bool shift, bool alt, const char* key) {
    const auto k = parseShortcut(text);
    return k && k->ctrl == ctrl && k->shift == shift && k->alt == alt && k->key == key;
}

}  // namespace

int main() {
    check(chord("T", false, false, false, "T") && chord("t", false, false, false, "T"), "a letter (upper case)");
    check(chord("Ctrl+Shift+S", true, true, false, "S") && chord("Alt+F4", false, false, true, "F4"), "modifiers");
    check(chord("Ctrl+0", true, false, false, "0") && chord("+", false, false, false, "+") && chord("Ctrl++", true, false, false, "+"),
          "digits and signs (Ctrl++ is Ctrl and +)");
    check(chord("Ctrl+,", true, false, false, ",") && chord("Del", false, false, false, "Del") && chord("F12", false, false, false, "F12"), "named keys");
    check(!parseShortcut("") && !parseShortcut("Ctrl+") && !parseShortcut("F25") && !parseShortcut("Shift+Banana"), "not a shortcut");

    Commands cmds;
    int grid = 0;
    bool on = false, can = true;
    Command c;
    c.id = "view.grid", c.label = "Show &grid", c.menu = "View";
    c.run = [&] { ++grid, on = !on; };
    c.checked = [&] { return on; };
    c.enabled = [&] { return can; };
    cmds.add(c);
    Command z;
    z.id = "view.fit", z.label = "&Fit map", z.menu = "View", z.run = [] {};
    cmds.add(z);
    Command l;
    l.id = "view.layer.units", l.menu = "View/Layers", l.run = [] {};
    cmds.add(l);
    check(cmds.find("view.grid") && !cmds.find("view.nothing"), "found by id");
    check(cmds.run("view.grid") && grid == 1 && cmds.find("view.grid")->isChecked(), "run by id; checked");
    can = false;
    check(!cmds.run("view.grid") && grid == 1, "a command that cannot run now does not run");
    check(!cmds.run("view.nothing"), "no such command");
    const auto view = cmds.inMenu("View");
    check(view.size() == 2 && view[0]->id == "view.grid" && view[1]->id == "view.fit", "a menu's commands in order (not its submenus)");
    Command again = z;
    again.label = "Fit";
    cmds.add(again);
    check(cmds.all().size() == 3 && cmds.find("view.fit")->label == "Fit", "the same id replaces the command");
    check(!cmds.find("view.fit")->isChecked() && cmds.find("view.fit")->canRun(), "no checked() is not checked; no enabled() can run");

    // Key texts: two keys, the order of the modifiers, the texts that are no key.
    {
        const auto two = parseKeys("Ctrl+K, G");
        check(two && two->first.ctrl && two->first.key == "K" && two->second && two->second->key == "G" && keysText(*two) == "Ctrl+K, G", "a two-key shortcut");
        check(parseKeys("Alt+Shift+PgUp") && keysText(*parseKeys("Alt+Shift+PgUp")) == "Alt+Shift+PgUp" && keysText(*parseKeys("Shift+Ctrl+Alt+N")) == "Ctrl+Alt+Shift+N",
              "the modifiers' order: Ctrl, Alt, Shift");
        check(keysText(*parseKeys("Ctrl++")) == "Ctrl++" && keysText(*parseKeys("Shift+=")) == "Shift+=" && keysText(*parseKeys("F13")) == "F13", "signs and F keys");
        check(!parseKeys("Ctrl+K,") && !parseKeys("Ctrl+K, ") && !parseKeys(", G") && !parseKeys("Banana"), "not keys");
    }
    // The keymap.
    {
        auto keys = [](std::initializer_list<const char*> l) {
            std::vector<KeySeq> out;
            for (const char* t : l) out.push_back(*parseKeys(t));
            return out;
        };
        Keymap map;
        map.setCommands({{"file.save", KeyScope::Everywhere, keys({"Ctrl+S"})},
                         {"edit.duplicate", KeyScope::Everywhere, keys({"Ctrl+D"})},
                         {"mode.doodads", KeyScope::Map, keys({"Ctrl+G"})},
                         {"view.grid", KeyScope::Everywhere, keys({"Ctrl+K, G"})},
                         {"view.hd", KeyScope::Everywhere, keys({"Ctrl+K, K"})},
                         {"help.about", KeyScope::Everywhere, {}}});
        map.setFixed({{*parseKeys("T"), KeyScope::Everywhere, "mode.terrain", "Modes"}, {*parseKeys("Alt+1"), KeyScope::Map, {}, "Symmetry"}});
        check(map.keys("file.save") == keys({"Ctrl+S"}) && map.keys("help.about").empty() && map.keys("nothing").empty() && !map.changed("file.save"),
              "the default keys");
        check(map.single(*parseShortcut("Ctrl+S")).size() == 1 && map.single(*parseShortcut("Ctrl+K")).empty() && map.isPrefix(*parseShortcut("Ctrl+K")) &&
                  !map.isPrefix(*parseShortcut("Ctrl+S")),
              "a single key and the first key of two");
        check(map.second(*parseShortcut("Ctrl+K"), *parseShortcut("G")).size() == 1 && map.second(*parseShortcut("Ctrl+K"), *parseShortcut("X")).empty(),
              "the second key");
        // Conflicts: the same key, a single key that is another's first key (and the other way round), a fixed key.
        auto clashIds = [&](const char* k, KeyScope s, const std::string& except = {}) {
            std::string out;
            for (const auto& c : map.clashes(*parseKeys(k), s, except)) out += (out.empty() ? "" : ",") + (c.fixed ? "fixed:" + c.fixed->what : c.command);
            return out;
        };
        check(clashIds("Ctrl+D", KeyScope::Everywhere, "help.about") == "edit.duplicate", "a key of another command");
        check(clashIds("Ctrl+D", KeyScope::Everywhere, "edit.duplicate").empty(), "the command's own key is no conflict");
        check(clashIds("Ctrl+K", KeyScope::Everywhere) == "view.grid,view.hd", "a single key that starts two-key shortcuts");
        check(clashIds("Ctrl+S, X", KeyScope::Everywhere) == "file.save", "a two-key shortcut that starts with a single key");
        check(clashIds("Ctrl+K, X", KeyScope::Everywhere).empty(), "another second key is no conflict");
        check(clashIds("T", KeyScope::Map) == "fixed:Modes" && clashIds("Alt+1", KeyScope::Everywhere) == "fixed:Symmetry", "a fixed key");
        check(clashIds("Ctrl+G", KeyScope::Everywhere) == "mode.doodads" && clashIds("Ctrl+G", KeyScope::Map) == "mode.doodads", "the Map scope overlaps Everywhere");
        // The user's changes: as differences; the same keys as the defaults is no change.
        map.setKeys("file.save", keys({"F12"}));
        check(map.changed("file.save") && map.keys("file.save") == keys({"F12"}) && map.single(*parseShortcut("Ctrl+S")).empty(), "a changed key");
        map.setKeys("edit.duplicate", {});
        check(map.changed("edit.duplicate") && map.keys("edit.duplicate").empty(), "no key (an empty list)");
        map.setKeys("view.grid", keys({"Ctrl+K, G"}));
        check(!map.changed("view.grid"), "the default keys are no change");
        auto saved = map.overrides();
        check(saved.size() == 2 && saved["file.save"] == std::vector<std::string>{"F12"} && saved["edit.duplicate"].empty(), "the changes to save");
        map.reset("file.save");
        check(!map.changed("file.save") && map.keys("file.save") == keys({"Ctrl+S"}), "reset one");
        // Read back: an unknown id is kept, a bad key is left out, a user's key wins over another command's default.
        std::vector<std::string> problems;
        map.loadOverrides({{"file.save", {"F12", "Ctrl+Banana", "F13"}}, {"some.future.command", {"Ctrl+Q"}}, {"help.about", {"Ctrl+D"}}},
                          [](const KeyChord& c) { return c.key != "F13"; }, &problems);
        check(map.keys("file.save") == keys({"F12"}) && problems.size() == 2, "bad keys are left out and named");
        auto loaded = map.overrides();
        check(loaded.count("some.future.command") && loaded["some.future.command"] == std::vector<std::string>{"Ctrl+Q"} && !map.changed("some.future.command"),
              "an unknown id is kept");
        check(map.keys("help.about") == keys({"Ctrl+D"}) && map.keys("edit.duplicate").empty() && !map.changed("edit.duplicate"),
              "the user's key wins over another command's default");
        map.resetAll();
        check(map.overrides().empty() && map.keys("edit.duplicate") == keys({"Ctrl+D"}), "reset all");
        // A change for an id that becomes a command later (the editor's command table fills after the start).
        map.loadOverrides({{"view.late", {"F7", "F13"}}}, [](const KeyChord& c) { return c.key != "F13"; });
        check(map.keys("view.late").empty() && map.overrides().count("view.late"), "a change for no command yet is kept");
        auto commands = map.commands();
        commands.push_back({"view.late", KeyScope::Everywhere, {}});
        map.setCommands(commands);
        check(map.changed("view.late") && map.keys("view.late") == keys({"F7"}), "the command that comes later gets its keys (the valid ones)");
        // A saved key that a fixed key has is left out and named (T is fixed everywhere; Alt+1 only in the Map scope).
        problems.clear();
        map.loadOverrides({{"file.save", {"T", "F12", "Alt+1"}}, {"mode.doodads", {"Alt+1", "T, X"}}, {"view.later", {"T"}}}, {}, &problems);
        check(map.keys("file.save") == keys({"F12"}) && map.keys("mode.doodads").empty() && problems.size() == 4,
              "a fixed key (or one that starts with it) is left out of the saved keys");
        commands = map.commands();
        commands.push_back({"view.later", KeyScope::Everywhere, {}});
        problems.clear();
        map.setCommands(commands, &problems);
        check(map.keys("view.later").empty() && map.changed("view.later") && problems.size() == 1, "... also for a command that comes later");
    }

    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
