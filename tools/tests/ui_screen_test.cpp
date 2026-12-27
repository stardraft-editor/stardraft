// The game's screens (stardraft/ui_screen.h): changes to a made-up screen, damaged files, and each screen of the game.
// ui_screen_test [<StarCraft folder> [<a mod's folder>...]]
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "stardraft/game_data.h"
#include "stardraft/mod_languages.h"
#include "stardraft/ui_screen.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() ? "" : (": " + more).c_str());
    bad += !ok;
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
static std::string str(const Bytes& b) { return std::string(b.begin(), b.end()); }

// `now` is `was` with one piece of it changed: that piece in both.
static std::pair<std::string, std::string> changed(const std::string& was, const std::string& now) {
    size_t a = 0, e = 0;
    while (a < was.size() && a < now.size() && was[a] == now[a]) ++a;
    while (e < was.size() - a && e < now.size() - a && was[was.size() - 1 - e] == now[now.size() - 1 - e]) ++e;
    return {was.substr(a, was.size() - a - e), now.substr(a, now.size() - a - e)};
}

// Odd on purpose: tabs, spaces, a property that nobody knows, its own order.
static const std::string kScreen =
    "\xEF\xBB\xBF{\r\n"
    "  \"type\": \"DIALOG\",\r\n"
    "  \"name\" : \"Test\",\r\n"
    "  \"rect\": [0,0,640,480],\r\n"
    "  \"style\": [\"DS_MODALFRAME\", \"WS_POPUP\"],\r\n"
    "  \"children\": [\r\n"
    "    {\r\n"
    "      \"type\": \"RECT\",\r\n"
    "      \"content\": \"glue\\\\test\\\\back.pcx\",\r\n"
    "      \"id\": 1,\r\n"
    "      \"rect\": [ 0, 0 ,640, 480 ],\r\n"
    "      \"flags\": [\"WS_VISIBLE\",\"CTRL_TRANSLUCENT\"],\r\n"
    "      \"mine\": { \"a\" : [1.50, null] },\r\n"
    "      \"children\": null\r\n"
    "    },\r\n"
    "\r\n"
    "    {\r\n"
    "      \"id\": 2,   \"type\": \"FLCBTN\",\r\n"
    "      \"content\": \"test-2\",\r\n"
    "      \"rect\": [100,100,200,100],\r\n"
    "      \"flags\": [\"WS_VISIBLE\",\"WS_HOTKEY\"],\r\n"
    "      \"children\": [\r\n"
    "        {\r\n"
    "          \"type\": \"HOTBOX\",\r\n"
    "          \"content\": \"\",\r\n"
    "          \"id\": 0,\r\n"
    "          \"rect\": [10,20,110,70],\r\n"
    "          \"flags\": null,\r\n"
    "          \"children\": null\r\n"
    "        }\r\n"
    "      ]\r\n"
    "    },\t{ \"type\": \"LTEXT\", \"rect\": [5,5,50,20] }\r\n"
    "  ]\r\n"
    "} \r\n";

static void changes() {
    UiScreenFile file;
    UiScreen s;
    std::string err;
    Bytes out;
    if (!file.read(bytes(kScreen), s, err)) return check(false, "read", err);
    check(s.name == "Test" && s.style.size() == 2 && s.controls.size() == 3 && s.controls[1].parts.size() == 1, "read: the controls and a part");
    check(s.controls[0].kind() == UiKind::Picture && s.controls[0].content == "glue\\test\\back.pcx" && s.controls[0].other.size() == 1, "read: a picture and its unknown property");
    const UiControl hot = s.controls[1].parts[0];
    check(hot.kind() == UiKind::ClickArea && hot.rect == UiRect{10, 20, 100, 50}, "a click area's edges are a place and a size");
    check(uiHotkey(s.controls[1], "s\x04S\x01tart") == 's' && !uiHotkey(s.controls[0], "start"), "a button's key");
    const int pic = s.controls[0].key, button = s.controls[1].key, label = s.controls[2].key;

    const auto text = [&](const UiScreen& now) {
        out.clear();
        if (!file.write(now, out, err)) return "error: " + err;
        UiScreenFile again;
        UiScreen r;
        if (!again.read(out, r, err)) return "not valid: " + err;
        return str(out);
    };
    const auto is = [&](const UiScreen& now, const std::string& from, const std::string& to, const std::string& what) {
        const std::string t = text(now);
        std::string want = kScreen;
        const size_t at = want.find(from);
        if (at == std::string::npos) return check(false, what, "the test is wrong");
        want.replace(at, from.size(), to);
        check(t == want, what, t == want ? "" : t.starts_with("error") || t.starts_with("not valid") ? t : "\"" + changed(want, t).second + "\"");
    };
    check(text(s) == kScreen, "no change: the same bytes");
    UiScreen n = s;
    check(uiSetRect(n, pic, {0, 7, 640, 480}, err), "move", err);
    is(n, "[ 0, 0 ,640, 480 ]", "[ 0, 7 ,640, 480 ]", "a new place: only its number");
    n = s, uiSetRect(n, hot.key, {12, 20, 100, 50}, err);
    is(n, "[10,20,110,70]", "[12,20,112,70]", "a click area moves: both edges");
    n = s, uiSetFile(n, pic, "glue\\test\\\"new\".dds", err);
    is(n, "glue\\\\test\\\\back.pcx", "glue\\\\test\\\\\\\"new\\\".dds", "another picture");
    n = s, uiSetText(n, button, "test-3", err);
    is(n, "\"test-2\"", "\"test-3\"", "another text");
    n = s, uiSetVisible(n, button, false, err);
    is(n, "[\"WS_VISIBLE\",\"WS_HOTKEY\"]", "[\"WS_HOTKEY\"]", "hide");
    n = s, uiSetVisible(n, label, true, err);
    is(n, "\"rect\": [5,5,50,20] }", "\"rect\": [5,5,50,20], \"flags\": [\"WS_VISIBLE\"] }", "show: a control with no flags gets them");
    n = s, uiSetId(n, label, 9, err);
    is(n, "[5,5,50,20] }", "[5,5,50,20], \"id\": 9 }", "an ID for a control with none");
    const UiScreen nine = n;
    check(!uiSetId(n, button, 9, err) && n == nine && uiSetId(n, label, 9, err) && uiSetId(n, button, -1, err) && uiSetId(n, label, -1, err), "an ID that another control has is refused, but not -1", err);
    check(uiFreeId(s) == -2 && uiSetId(n, button, -2, err) && uiFreeId(n) == -3, "a free ID", err);
    n = s, uiSetType(n, label, "CTEXT", err);
    is(n, "\"LTEXT\"", "\"CTEXT\"", "another type");
    n = s, uiSetOther(n, pic, "mine", "{\"a\":2}", err);
    is(n, "{ \"a\" : [1.50, null] }", "{\"a\":2}", "an unknown property");
    n = s, n.style.push_back("WS_BORDER"), n.name = "Best", n.rect.w = 320;
    check(text(n).find("\"name\" : \"Best\",\r\n  \"rect\": [0,0,320,480],\r\n  \"style\": [\"DS_MODALFRAME\", \"WS_POPUP\", \"WS_BORDER\"],\r\n") != std::string::npos, "the screen's own values");

    n = s, uiDelete(n, label, err);
    is(n, ",\t{ \"type\": \"LTEXT\", \"rect\": [5,5,50,20] }", "", "delete the last control");
    n = s, uiDelete(n, hot.key, err);
    check(n.controls[1].parts.empty() && text(n).find("\"children\": []\r\n    },\t{") != std::string::npos, "delete the only part");
    n = s;
    const int copy = uiCopy(n, pic, err);
    check(copy && uiFind(n, copy)->id == -2 && n.controls[1].key == copy && text(n).find("null\r\n    },\r\n    {\r\n      \"type\": \"RECT\"") != std::string::npos, "copy: after the control, with a free ID");
    check(uiSetRect(n, copy, {1, 2, 3, 4}, err) && text(n).find("\"rect\": [ 1, 2 ,3, 4 ]") != std::string::npos && text(n).find("\"mine\": { \"a\"") != text(n).rfind("\"mine\": { \"a\""), "change the copy: the control stays, unknown properties too");
    n = s;
    const int copied = uiCopy(n, button, err);
    check(copied && n.controls[2].parts[0].key != hot.key && uiSetRect(n, n.controls[2].parts[0].key, {0, 0, 5, 5}, err) && n.controls[1].parts[0].rect == hot.rect, "a copy has its own parts");
    n = s;
    check(uiOrder(n, label, -1, err) && n.controls[1].key == label && uiOrder(n, label, -9, err) && n.controls[0].key == label && uiOrder(n, label, 2, err) && text(n) == kScreen, "order: to the back and to the front again");
    n = s;
    const int added = uiAdd(n, UiKind::DropDown, {1, 2, 30, 20}, err);
    check(added && text(n).find("20] },\r\n    {\r\n      \"type\": \"COMBOBOX\",\r\n") != std::string::npos, "a new control");
    const int part = uiAdd(n, UiKind::TextArea, {1, 2, 3, 4}, err, button);
    check(part && text(n).find("\"type\": \"TEXTBOX\"") != std::string::npos && text(n).find("\"rect\": [1,2,4,6]") != std::string::npos, "a new part: its edges");
    UiScreen back;
    UiScreenFile again;
    check(again.read(bytes(text(n)), back, err) && back.controls.size() == 4 && back.controls[1].parts.size() == 2 && back.controls[3].id == uiFind(n, added)->id, "and read again");
    const int art = uiAdd(n, UiKind::ArtButton, {0, 0, 9, 9}, err);
    check(art && uiAdd(n, UiKind::Animation, {}, err, art) && uiSetFile(n, uiFind(n, art)->parts[0].key, "glue\\a.webm", err) && again.read(bytes(text(n)), back, err) && back.controls[4].parts.size() == 1, "a new button with a new part", err);
    n = s, n.controls.clear();
    check(text(n).find("\"children\": []\r\n}") != std::string::npos, "no controls");
    check(uiCheck(s).empty(), "nothing wrong with the screen");

    // What the game would not take.
    n = s;
    check(!uiSetRect(n, pic, {0, 0, -1, 5}, err) && !uiSetRect(n, pic, {40000, 0, 1, 5}, err) && !uiSetRect(n, hot.key, {32767, 0, 1, 1}, err), "refused: a place that is too large", err);
    check(!uiSetFile(n, pic, "a.png", err) && !uiSetFile(n, button, "a.dds", err) && !uiSetText(n, pic, "x", err) && !uiSetText(n, button, "\xFF", err), "refused: a wrong file or text", err);
    check(!uiSetFlag(n, pic, "WS_NOTHING", true, err) && !uiSetType(n, pic, "BUTTON", err) && !uiSetType(n, button, "RECT", err) && !uiSetId(n, pic, 70000, err), "refused: a word that the game does not have", err);
    check(!uiSetVisible(n, hot.key, false, err) && !uiAdd(n, UiKind::TextArea, {}, err) && !uiAdd(n, UiKind::Button, {}, err, button) && !uiAdd(n, UiKind::Other, {}, err), "refused: a part in the wrong place", err);
    check(!uiSetOther(n, pic, "mine", "[1,", err) && !uiSetOther(n, pic, "mine", "1 2", err) && !uiSetOther(n, pic, "rect", "1", err) && !uiSetOther(n, pic, "mine", "", err), "refused: a value that is not JSON", err);
    check(!uiDelete(n, 99, err) && !uiCopy(n, 99, err) && !uiOrder(n, 99, 1, err) && n == s, "refused: a control that is not there, and nothing changed", err);
    n.controls[0].rect.x = 1 << 20;
    check(!file.write(n, out, err), "a number that is too large is not written", err);
    n = s, n.controls[0].source = 77;
    check(!file.write(n, out, err) && !UiScreenFile().write(s, out, err), "a control of another file", err);
    n = s, n.controls[2].type = "THING", n.controls[2].flags = {"WS_THING"}, n.controls[2].id = 1;
    check(uiCheck(n).size() == 3, "the check finds a wrong type, flag and ID");

    // One line, line feeds, tabs.
    const std::string flat = "{\"type\":\"DIALOG\",\"rect\":[0,0,1,1],\"children\":[{\"type\":\"RECT\",\"rect\":[0,0,1,1]}]}";
    check(again.read(bytes(flat), s, err) && uiAdd(s, UiKind::Web, {1, 1, 1, 1}, err) && again.write(s, out, err) && str(out).find('\n') == std::string::npos && again.read(out, back, err) && back.controls.size() == 2, "a file on one line stays one", err);
    const std::string tabs = "{\n\t\"type\": \"DIALOG\",\n\t\"rect\": [0,0,1,1],\n\t\"children\": null\n}";
    check(again.read(bytes(tabs), s, err) && uiAdd(s, UiKind::Web, {1, 1, 1, 1}, err) && again.write(s, out, err) && str(out).find("[\n\t\t{\n\t\t\t\"type\": \"WEBBROWSER\",\n") != std::string::npos && str(out).find('\r') == std::string::npos, "a file with tabs gets tabs", err);
}

static void damaged() {
    UiScreen s;
    UiScreenFile file;
    std::string err;
    const auto refused = [&](const std::string& what, const std::string& text) {
        err.clear();
        const bool read = file.read(bytes(text), s, err);
        check(!read && !err.empty(), "refused: " + what, err);
    };
    const auto one = [](const std::string& control) { return "{\"type\":\"DIALOG\",\"rect\":[0,0,1,1],\n\"children\":[" + control + "]}"; };
    refused("an empty file", "");
    refused("a list", "[]");
    refused("another type", "{\"type\":\"MENU\",\"rect\":[0,0,1,1]}");
    refused("text after the end", one("") + "x");
    refused("a comma too many", "{\"type\":\"DIALOG\",\"rect\":[0,0,1,1],}");
    refused("no colon", "{\"type\" \"DIALOG\"}");
    refused("an open text", "{\"type\":\"DIALOG");
    refused("a line end in a text", "{\"type\":\"DIA\nLOG\"}");
    refused("a wrong escape", one("{\"type\":\"\\q\",\"rect\":[0,0,1,1]}"));
    refused("half a letter", one("{\"type\":\"\\ud800\",\"rect\":[0,0,1,1]}"));
    refused("not UTF-8", one("{\"type\":\"\xFF\",\"rect\":[0,0,1,1]}"));
    refused("a name twice", one("{\"type\":\"RECT\",\"type\":\"RECT\",\"rect\":[0,0,1,1]}"));
    refused("a control with no type", one("{\"rect\":[0,0,1,1]}"));
    refused("a control with no place", one("{\"type\":\"RECT\"}"));
    refused("3 numbers", one("{\"type\":\"RECT\",\"rect\":[0,0,1]}"));
    refused("a very large number", one("{\"type\":\"RECT\",\"rect\":[0,0,1,1e999]}"));
    refused("a large number", one("{\"type\":\"RECT\",\"rect\":[0,0,1,99999999999999999999]}"));
    refused("half a number", one("{\"type\":\"RECT\",\"rect\":[0,0,1,1.5]}"));
    refused("a number with a zero before it", one("{\"type\":\"RECT\",\"rect\":[0,0,1,01]}"));
    refused("flags that are no words", one("{\"type\":\"RECT\",\"rect\":[0,0,1,1],\"flags\":[1]}"));
    refused("controls that are no list", "{\"type\":\"DIALOG\",\"rect\":[0,0,1,1],\"children\":{}}");
    refused("a control that is a number", one("5"));
    refused("100000 levels", one(std::string(100000, '[')));
    std::string deep;
    for (int i = 0; i < 20; ++i) deep += "{\"type\":\"RECT\",\"rect\":[0,0,1,1],\"children\":[";
    for (int i = 0; i < 20; ++i) deep += "]}";
    refused("20 levels of controls", one(deep));
    std::string many = "0";
    for (int i = 0; i < 300000; ++i) many += ",0";
    refused("300000 values", "[" + many + "]");
    refused("a file of 5 MB", std::string(5u << 20, ' '));
    // Each cut and each changed byte of a good file: an answer, and what is read can be written.
    int crashes = 0;
    Bytes out;
    for (size_t i = 0; i < kScreen.size(); ++i)
        for (const char* c : {"", "\"", "[", "}", "\\", "9", "\x80"}) {
            std::string t = kScreen;
            if (*c) t[i] = *c;
            else t.resize(i);
            UiScreen r;
            if (file.read(bytes(t), r, err) && (!file.write(r, out, err) || str(out) != t)) ++crashes;
        }
    check(!crashes, "damaged files: each one that is read is written the same");
}

static void texts() {
    const std::string list = "[\r\n  {\r\n    \"id\": \"a-1\",\r\n    \"Key\": \"a-1\",\r\n    \"Value\": \"s\\\\u0004S\\\\u0001tart\"\r\n  },\r\n  {\"Key\":\"a-2\", \"Value\":\"two\\\\nlines\"}\r\n]";
    UiTexts t;
    std::string err;
    Bytes out;
    check(t.read(bytes(list), err) && t.find("a-1") && *t.find("a-1") == "s\x04S\x01tart" && *t.find("a-2") == "two\nlines" && !t.find("a-3"), "the texts and their control characters", err);
    check(t.write(out, err) && str(out) == list, "texts: no change, the same bytes", err);
    t.set("a-2", "\x03" "Go \\ \"now\"\n");
    std::string want = list;
    want.replace(want.find("two\\\\nlines"), 11, "\\\\u0003Go \\\\\\\\ \\\"now\\\"\\\\n");
    check(t.write(out, err) && str(out) == want, "a changed text: only its value", err);
    t.set("a-3", "new");
    UiTexts r;
    check(t.write(out, err) && r.read(out, err) && r.all() == t.all() && r.all().size() == 3, "a new text", err);
    // Entries that go: the commas stay right, and the order of the others too.
    const auto keysOf = [](const UiTexts& x) {
        std::string o;
        for (const std::string& k : x.keys()) o += k + " ";
        return o;
    };
    for (const char* form : {"[{\"Key\":\"%s\",\"Value\":\"1\"}, ", "[\n  {\n    \"Key\": \"%s\",\n    \"Value\": \"1\"\n  },\n  "}) {
        std::string l;
        for (const char* k : {"z", "b", "m", "a"}) {
            char one[128];
            std::snprintf(one, sizeof one, form, k);
            l += l.empty() ? one : one + 1;
        }
        l = l.substr(0, l.find_last_of(',')) + "]\n";
        for (int gone = 0; gone < 16; ++gone)
            for (const bool fresh : {false, true}) {
                UiTexts x, y;
                bool ok = x.read(bytes(l), err) && keysOf(x) == "z b m a ";
                std::string want;
                for (int k = 0; k < 4; ++k) {
                    const std::string key(1, "zbma"[k]);
                    if (gone >> k & 1) x.erase(key);
                    else want += key + " ";
                }
                if (fresh) x.set("q", "new"), x.set("c", "new"), want += "q c ";
                ok = ok && x.write(out, err) && y.read(out, err) && keysOf(y) == want && y.all() == x.all();
                if (!ok || (!gone && !fresh && out != bytes(l))) check(false, "texts that go: " + std::to_string(gone) + (fresh ? " and new ones" : ""), std::string(out.begin(), out.end()) + err);
            }
    }
    UiTexts none;
    none.set("a-1", "x");
    check(none.write(out, err) && r.read(out, err) && r.all() == none.all(), "a new file", err);
    check(!r.read(bytes("{}"), err) && !r.read(bytes("[{\"Key\":\"a\"}]"), err) && !r.read(bytes("[1]"), err), "refused: not a list of texts", err);
    t.set("a-1", "\xFF");
    check(!t.write(out, err), "refused: a text that is not UTF-8", err);
}

// `a` is `b`, but for their numbers in the screen.
static bool alike(const UiControl& a, const UiControl& b) {
    UiControl x = a, y = b;
    x.key = y.key = x.source = y.source = 0, x.parts.clear(), y.parts.clear();
    return x == y && a.parts.size() == b.parts.size() && std::equal(a.parts.begin(), a.parts.end(), b.parts.begin(), alike);
}
static bool alike(const UiScreen& a, const UiScreen& b) { return a.controls.size() == b.controls.size() && std::equal(a.controls.begin(), a.controls.end(), b.controls.begin(), [](const auto& x, const auto& y) { return alike(x, y); }); }

// The game's own controls stay in the screen, but for one whose ID another control has.
static void roles() {
    UiScreenFile file, again;
    UiScreen game, s, r;
    std::string err;
    Bytes out;
    if (!file.read(bytes(kScreen), game, err)) return check(false, "roles: read", err);
    game.controls[2].id = 9, game.controls[2].content = "test-9";
    s = game;
    const int pic = s.controls[0].key, button = s.controls[1].key, label = s.controls[2].key, part = s.controls[1].parts[0].key;
    check(uiMissing(s, game).empty() && uiGameControl(s, game, s.controls[1]) == &game.controls[1], "roles: nothing is missing");
    const int own = uiAdd(s, UiKind::TextLeft, {1, 1, 50, 20}, err);
    uiSetText(s, own, "mine-1", err);
    const UiScreen added = s;
    check(own && !uiGameControl(s, game, *uiFind(s, own)) && uiSetRole(s, game, own, 9, err) && s.controls.size() == 3 && !uiFind(s, label) && uiFind(s, own)->id == 9 && uiMissing(s, game).empty(), "a role: the ID, and the game's control goes", err);
    check(file.write(s, out, err) && again.read(out, r, err) && r.controls.size() == 3 && r.controls[2].id == 9 && r.controls[2].content == "mine-1", "a role: written and read again", err);
    UiScreen n = s;
    check(uiSetRole(n, game, own, -7, err) && alike(n.controls[2], game.controls[2]) && uiFind(n, own)->id == -7 && n.controls.size() == 4, "no role: the game's control is back at its place", err);
    n = s;
    check(uiRemove(n, game, own, err) && alike(n, game), "the added control goes: the screen is as before", err);
    n = added;
    n.controls[2].rect.x = 77;
    check(uiSetRole(n, game, own, 9, err) && uiRemove(n, game, own, err) && n.controls[2].rect.x == 77 && file.write(n, out, err) && again.read(out, r, err) && alike(r, n), "it comes back as the mod had it", err);
    n = added;
    check(uiRemove(n, game, own, err) && alike(n, game), "an added control with no role goes alone", err);
    n = added;
    const int two = uiAdd(n, UiKind::TextLeft, {1, 1, 50, 20}, err);
    uiSetText(n, two, "mine-2", err);
    check(uiSetRole(n, game, two, 9, err), "a second control", err);
    const UiScreen before = n;
    check(!uiSetRole(n, game, own, 9, err) && n == before, "refused: the ID that another added control has", err);
    check(!uiSetRole(n, game, part, 9, err) && !uiSetRole(n, game, 99, 9, err) && n == before, "refused: a part, and a control that is not there", err);
    check(uiSetRole(n, game, two, 1, err) && !uiFind(n, pic) && n.controls[1].id == 9 && n.controls.size() == 4, "from one role to another: the first control is back", err);

    // Read again: which control is the mod's is in a text beside the screen, also for one that looks like the game's.
    n = game, n.controls[2].content.clear();
    const UiScreen bare = n;
    n.controls[0].rect.y = 33;
    uiOrder(n, pic, 1, err);  // (the mod's order: 2, 1, 9)
    UiScreen want = n;
    const int twin = uiCopy(n, pic, err), empty = uiCopy(n, label, err);
    uiSetRect(n, twin, {5, 6, 7, 8}, err), uiSetRect(n, empty, {15, 6, 7, 8}, err);
    const int ownTwin = uiFind(n, twin)->id, ownEmpty = uiFind(n, empty)->id;
    check(uiSetRole(n, bare, twin, 1, err) && uiSetRole(n, bare, empty, 9, err) && n.controls.size() == 3 && !uiGameControl(n, bare, *uiFind(n, twin)) && !uiGameControl(n, bare, *uiFind(n, empty)), "a copy of the game's picture and of a text without content", err);
    const std::string kept = uiStandInsWrite("", "rez\\A.ui.json", {{"m", &n}});
    check(file.write(n, out, err) && again.read(out, r, err), "written and read again", err);
    uiStandInsRead(kept, "REZ\\a.ui.json", "m", bare, r);
    const auto with = [](UiScreen& s, int id) -> UiControl& { return *std::find_if(s.controls.begin(), s.controls.end(), [&](const auto& c) { return c.id == id; }); };
    check(r.standIns.size() == 2 && r.standIns[1].own == ownTwin && r.standIns[9].own == ownEmpty && !uiGameControl(r, bare, with(r, 1)) && !uiGameControl(r, bare, with(r, 9)) && uiGameControl(r, bare, with(r, 2)), "they are the mod's still");
    UiScreen back = r;
    check(uiRemove(back, bare, with(back, 1).key, err) && uiRemove(back, bare, with(back, 9).key, err) && alike(back, want) && back.standIns.empty(), "without them: the mod's places and its order", err);
    back = r;
    check(uiSetRole(back, bare, with(back, 1).key, ownTwin, err) && uiSetRole(back, bare, with(back, 9).key, ownEmpty, err) && back.controls.size() == 5 && back.controls[0].id == 2 && with(back, 1).rect.y == 33, "no role after a new reading", err);
    const int three = uiAdd(r, UiKind::Picture, {0, 0, 9, 9}, err);
    UiScreen full = r;
    check(!uiSetRole(r, bare, three, 1, err) && r == full, "refused: the ID of the mod's picture, which another picture has", err);
    UiScreen other = r;
    with(other, 1).rect.x = 0;
    uiStandInsRead(kept, "rez\\A.ui.json", "m", bare, other);
    check(!other.standIns.contains(1) && other.standIns.contains(9) == (with(other, 9).rect == with(n, 9).rect), "a picture of the game's name at another place is not known to be the mod's");
    uiStandInsRead(kept, "rez\\B.ui.json", "m", bare, other);
    check(other.standIns.empty(), "another screen");
    uiStandInsRead("{\"screens\": {\"rez\\\\a.ui.json\": {\"m\": [3, {\"id\": 1}, {\"id\": \"x\"}]}}}", "rez\\A.ui.json", "m", bare, other);
    uiStandInsRead("not json", "rez\\A.ui.json", "m", bare, other);
    check(other.standIns.empty(), "a damaged text");
    const std::string both = uiStandInsWrite(kept, "SD\\rez\\B.ui.json", {{"m", &n}});
    uiStandInsRead(both, "rez\\A.ui.json", "m", bare, n);
    check(n.standIns.size() == 2 && uiStandInsWrite(both, "sd\\rez\\b.ui.json", {{"m", &bare}}) == kept && uiStandInsWrite(kept, "rez\\A.ui.json", {{"m", &bare}}).empty(), "two screens in one text");

    // Versions: each file has its own.
    const char* const A = "rez\\A.ui.json";
    const auto marks = [&](const std::string& text, const char* mark) {
        UiScreen s = n;
        return uiStandInsRead(text, A, mark, bare, s), s.standIns.size();
    };
    std::string many = uiStandInsWrite("", A, {{"0", &bare}, {"1", &n}});
    check(marks(many, "0") == 0 && marks(many, "1") == 2 && marks(many, "?") == 2, "a version without stand-ins is known; one that is not known has the last ones");
    many = uiStandInsWrite(many, A, {{"1", &n}, {"2", &n}});
    check(marks(many, "0") == 0 && marks(many, "2") == 2 && many.find("\"own\"") == many.rfind("\"own\"", many.find("\"own\"") + 1) && many.size() < kept.size() + 60, "equal lists once");
    many = uiStandInsWrite(many, A, {{"2", &n}, {"3", &bare}});
    check(marks(many, "3") == 0 && marks(many, "?") == 0 && marks(many, "2") == 2, "the last one without any");
    many = uiStandInsWrite(many, A, {{"3", &bare}, {"2", &n}});  // (Previous version)
    check(marks(many, "3") == 0 && marks(many, "?") == 2 && marks(many, "2") == 2, "and back");
    for (const char* m : {"4", "5", "6", "7"}) many = uiStandInsWrite(many, A, {{m, &bare}});
    check(many.empty(), "no version has any: nothing", many);
    const std::string damaged = kept.substr(0, kept.size() - 6);
    many = damaged;
    for (int i = 0; i < 5; ++i) many = uiStandInsWrite(many + (i ? "x" : ""), A, {{"m", &n}});
    check(many == kept, "a damaged text is not copied into the new one");
    UiScreen changed = bare;  // (the game's own picture where the stand-in was)
    changed.controls[0].rect = {5, 6, 7, 8};
    uiStandInsRead(uiStandInsWrite("", A, {{"0", &changed}, {"1", &n}}), A, "0", bare, changed);
    check(changed.standIns.empty() && uiGameControl(changed, bare, changed.controls[0]), "a known version without any: the game's changed picture stays the game's");
    std::string wrong = kept;
    const size_t at9 = wrong.find("\"children\": [{\"type\": \"LTEXT\"");
    check(at9 != std::string::npos, "the text has the game's label");
    if (at9 != std::string::npos) wrong.replace(at9 + 23, 5, "RTEXT");
    uiStandInsRead(wrong, "rez\\A.ui.json", "m", bare, r = n);
    check(r.standIns.size() == 2 && !r.standIns[9].game && r.standIns[1].game, "a replaced control of another type is refused");

    // The order, when more than one control is out.
    const auto order = [&](const std::string& what, const std::vector<std::vector<int>>& moves, size_t ground) {
        UiScreen g, w;
        for (size_t i = 0; i < ground; ++i) {
            const int k = uiAdd(g, UiKind::TextLeft, {int(i), 0, 9, 9}, err);
            uiSetId(g, k, int(i) + 1, err), uiSetText(g, k, "g" + std::to_string(i + 1), err);
        }
        w = g;
        std::vector<int> mine;
        for (int i = 0; i < 2; ++i) mine.push_back(uiAdd(w, UiKind::TextLeft, {99, i, 9, 9}, err)), uiSetText(w, mine.back(), "m" + std::to_string(i), err);
        const UiScreen start = w;
        const int own[2] = {uiFind(w, mine[0])->id, uiFind(w, mine[1])->id};
        bool ok = true;
        for (const auto& v : moves) {
            ok = ok && uiSetRole(w, g, mine[size_t(v[0])], v[1] ? v[1] : own[v[0]], err);
            const std::string t = uiStandInsWrite("", "rez\\A.ui.json", {{"m", &w}});  // (read again after each)
            uiStandInsRead(t, "rez\\A.ui.json", "m", g, w);
        }
        check(ok && w.standIns.empty() && alike(w, start), "the order: " + what, err);
    };
    order("one control as 1, then as 2", {{0, 1}, {0, 2}, {0, 0}}, 2);
    order("one control as 2, then as 3", {{0, 2}, {0, 3}, {0, 0}}, 3);
    order("one control as 3, 2, 1", {{0, 3}, {0, 2}, {0, 1}, {0, 0}}, 4);
    for (const int a : {1, 2, 3, 4})
        for (const int c : {1, 2, 3, 4})
            for (const int first : {0, 1})
                if (a != c) order("two controls, as " + std::to_string(a) + " and " + std::to_string(c), {{0, a}, {1, c}, {first, 0}, {1 - first, 0}}, 4);
    order("two controls, one of them two times", {{0, 2}, {1, 3}, {0, 1}, {1, 4}, {0, 0}, {1, 0}}, 4);

    // A mod's screen without the controls of the game.
    n = game, n.controls.clear();
    const int alone = uiAdd(n, UiKind::TextLeft, {1, 1, 50, 20}, err);
    uiSetId(n, alone, -50, err);
    check(uiMissing(n, game).size() == 3, "three are missing");
    bool all = true;
    for (const UiControl* g : uiMissing(n, game)) {
        const int k = uiPutBack(n, game, *g, err);
        all = all && k && uiSetVisible(n, k, false, err);
    }
    check(all && uiMissing(n, game).empty() && n.controls.size() == 4 && n.controls[0].id == 1 && n.controls[1].id == 2 && n.controls[2].id == 9 && n.controls[1].parts.size() == 1 && !n.controls[1].has("WS_VISIBLE") && n.controls[3].key == alone,
          "they are back, hidden, in their order", err);
    check(!uiPutBack(n, game, game.controls[0], err) && !uiPutBack(n, game, *uiFind(n, alone), err), "refused: one that is there, and one that the game does not have", err);
    UiScreen low = game;
    low.controls[0].id = -2, low.controls[2].id = -1;
    check(uiMissing(UiScreen(), low).size() == 1 && uiFreeId(UiScreen(), &low) == -3 && uiFreeId(UiScreen()) == -2, "IDs below 0: no claim that one is missing, and no new control gets one of the game's");

    // The parts of a button.
    n = game;
    check(uiPartStays(n, game, part) && !uiPartStays(n, game, button) && !uiPartStays(n, UiScreen(), part), "a part of the game's button stays");
    const int more = uiAdd(n, UiKind::ClickArea, {0, 0, 5, 5}, err, button);
    check(more && !uiPartStays(n, game, more) && uiRemove(n, game, more, err) && uiPartStays(n, game, part), "an added part goes", err);
}

struct Totals {
    int screens = 0, controls = 0, unread = 0, notSame = 0, wrongChange = 0, wrongCopy = 0, wrongRole = 0, problems = 0;
    std::string first;
};
// Reads the screen, writes it, and changes one value after the other.
static void screen(const std::string& name, const Bytes& b, Totals& t) {
    UiScreenFile file;
    UiScreen s;
    std::string err;
    Bytes out;
    const auto note = [&](int& count, const std::string& what) {
        if (!count++ && t.first.empty()) t.first = name + ": " + what;
    };
    ++t.screens;
    if (!file.read(b, s, err)) return note(t.unread, err);
    if (!file.write(s, out, err) || out != b) note(t.notSame, err);
    for (const UiProblem& p : uiCheck(s)) note(t.problems, p.text);
    const std::string was = str(b);
    std::vector<int> keys;
    const auto collect = [&](auto&& self, const std::vector<UiControl>& list) -> void {
        for (const UiControl& c : list) keys.push_back(c.key), self(self, c.parts);
    };
    collect(collect, s.controls);
    t.controls += int(keys.size());
    for (const int k : keys) {
        UiScreen n = s;
        UiControl& c = *uiFind(n, k);
        // The ID and the text have marks that no file has: the piece that changed is a part of the value.
        const std::string id = std::to_string(c.id);
        c.id = 31999;
        const bool idOk = file.write(n, out, err) && was.size() + 5 - id.size() == out.size();
        const auto [idWas, idNow] = changed(was, str(out));
        n = s, uiFind(n, k)->content += "~";
        const bool textOk = file.write(n, out, err) && changed(was, str(out)) == std::pair<std::string, std::string>("", "~");
        if (!idOk || !textOk || id.find(idWas) == std::string::npos || std::string("31999").find(idNow) == std::string::npos) note(t.wrongChange, "control " + std::to_string(k));
        // A copy, and then not: the same bytes. A deleted control: one piece less.
        n = s;
        const int copy = uiCopy(n, k, err);
        UiScreen r;
        UiScreenFile again;
        const bool copied = copy && file.write(n, out, err) && again.read(out, r, err) && out.size() > b.size();
        const bool gone = uiDelete(n, copy, err) && file.write(n, out, err) && out == b;
        const bool less = uiDelete(n, k, err) && file.write(n, out, err) && again.read(out, r, err) && changed(was, str(out)).second.size() <= 2;
        if (!copied || !gone || !less) note(t.wrongCopy, "control " + std::to_string(k) + " " + err);
    }
    // Another control takes the ID of each control, and gives it back: the screen is as before, in the file too.
    for (const UiControl& g : s.controls) {
        if (g.id == -1) continue;
        UiScreen n = s, r;
        UiScreenFile again;
        const int own = uiAdd(n, UiKind::TextLeft, {1, 1, 9, 9}, err);
        uiSetText(n, own, "mine-1", err);
        const bool taken = uiSetRole(n, s, own, g.id, err) && n.controls.size() == s.controls.size() && uiFind(n, own)->id == g.id && uiMissing(n, s).empty();
        const bool back = taken && uiRemove(n, s, own, err) && alike(n, s) && file.write(n, out, err) && again.read(out, r, err) && alike(r, s);
        if (!back) note(t.wrongRole, "ID " + std::to_string(g.id) + " " + err);
    }
}
static void report(const std::string& of, const Totals& t) {
    std::printf("      %s: %d screens, %d controls\n", of.c_str(), t.screens, t.controls);
    check(t.screens && !t.unread && !t.notSame, of + ": read and written, the same bytes", t.first);
    check(!t.wrongChange, of + ": one value changed, only its text", t.first);
    check(!t.wrongCopy, of + ": copy and delete", t.first);
    check(!t.wrongRole, of + ": the ID of each control to another one and back", t.first);
}

static void game(const fs::path& dir) {
    GameData g;
    std::string err;
    if (!g.open(dir, err)) return check(false, "open the game", err);
    Totals t;
    int lists = 0, badLists = 0, notThere = 0;
    const auto start = std::chrono::steady_clock::now();
    for (const std::string& f : g.listFiles()) {
        std::string l = f;
        for (char& c : l) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
        const bool ui = l.ends_with(".ui.json"), list = l.ends_with("\\rc3.json");
        Bytes b, out;
        if (!ui && !list) continue;
        if (!g.readFile(f, b, err)) {  // (a language that is not installed)
            ++notThere;
            continue;
        }
        if (ui) screen(f, b, t);
        UiTexts x;
        if (list && ++lists && (!x.read(b, err) || !x.write(out, err) || out != b)) ++badLists;
    }
    report("the game", t);
    check(!t.problems, "the check finds nothing in the game's own screens", t.first);
    check(lists && !badLists, "the lists of texts: the same bytes", std::to_string(lists));
    std::printf("      %d files not installed, %lld ms\n", notThere, static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()));

    // A mod with a screen that has two controls (tools/tests/data/screen-mod).
    const auto lost = screenProblems(ModFolderFiles(g, fs::path(__FILE__).parent_path() / "data" / "screen-mod"));
    check(lost.size() == 1 && lost[0].starts_with("rez\\gluMain.ui.json: 22 controls of the game are missing."), "a mod's screen without the game's controls", lost.empty() ? "no problem" : lost[0]);
    check(screenProblems(ModFolderFiles(g, fs::path(__FILE__).parent_path() / "data" / "lang-mod")).size() == 2 && screenProblems(ModFolderFiles(g, fs::path(__FILE__).parent_path() / "data" / "list-mod")).empty(), "and one for all languages and for Korean; a mod with no screens");

    std::string missing;
    for (const UiScreenName& n : uiKeyScreens())
        if (!g.hasFile("SD\\" + std::string(n.file)) || !g.hasFile("locales\\enUS\\Assets\\" + std::string(n.file))) missing += std::string(n.file) + " ";
    check(missing.empty(), "the key screens are the game's files", missing);
}

static void mod(const fs::path& dir) {
    Totals t;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (!name.ends_with(".ui.json")) continue;
        std::ifstream in(it->path(), std::ios::binary);
        screen(name, Bytes(std::istreambuf_iterator<char>(in), {}), t);
    }
    report("a mod", t);
    std::printf("      problems: %d\n", t.problems);
}

static void places() {
    std::map<std::string, UiRect> p;
    std::string err;
    check(uiAnimationPlaces(bytes("\xEF\xBB\xBF{\"flc\": {\"glue/Test\\\\A.webm\": [-5, 6, 70, 80], \"b.webm\": [1, 2, 3], \"c.webm\": [1, 2, 3, \"4\"]}}"), p, err) && p.size() == 1 && p["glue\\test\\a.webm"] == UiRect{-5, 6, 70, 80},
          "the places of the animations; one that is not four numbers is left out", err);
    check(!uiAnimationPlaces(bytes("{\"flc\": [1]}"), p, err) && !uiAnimationPlaces(bytes("{\"flc\": {"), p, err) && !err.empty(), "refused: a file without the list");
}

// 2000 edits in a row, as the page makes them (views_mod_screens.inc): the screen's file, then the stand-ins.
static void manyEdits() {
    using Clock = std::chrono::steady_clock;
    const fs::path mod = fs::temp_directory_path() / ("stardraft-screens-" + std::to_string(Clock::now().time_since_epoch().count()));
    const GameData none;
    const ModFolderFiles files(none, mod);
    const std::string place = "rez\\A.ui.json";
    UiScreen game, s;
    UiScreenFile file;
    std::string err;
    if (!file.read(bytes(kScreen), game, err)) return check(false, "many edits: read", err);
    s = game;
    const int own = uiCopy(s, s.controls[0].key, err);
    bool ok = uiSetRole(s, game, own, 1, err);
    Bytes last = bytes(kScreen), older = last;
    UiScreen lastScreen = game, olderScreen = game;
    double first = 0, end = 0, wholeFirst = 0, wholeEnd = 0;
    size_t size = 0;
    constexpr int kEdits = 2000, kPart = 200;
    for (int i = 0; ok && i < kEdits; ++i) {
        uiSetRect(s, i % 2 ? own : s.controls.back().key, {i, i % 7, 50, 20}, err);
        Bytes out;
        const auto from = Clock::now();
        ok = file.write(s, out, err) && files.write(place, out, err);
        const auto mid = Clock::now();
        ok = ok && screenStandInsWrite(files, place, {{&last, &lastScreen}, {&out, &s}}, err);
        const auto to = Clock::now();
        const double ms = std::chrono::duration<double, std::milli>(to - mid).count(), all = std::chrono::duration<double, std::milli>(to - from).count();
        if (i < kPart) first += ms, wholeFirst += all;
        if (i >= kEdits - kPart) end += ms, wholeEnd += all;
        older = std::move(last), olderScreen = std::move(lastScreen), last = std::move(out), lastScreen = s;
    }
    std::error_code ec;
    size = size_t(fs::file_size(mod / ".stardraft" / "screens.json", ec));
    std::printf("      %d edits: screens.json has %d bytes; its part of an edit is %.2f ms (first %d) and %.2f ms (last %d), an edit on the disk %.2f and %.2f ms\n", kEdits, int(size), first / kPart, kPart, end / kPart, kPart, wholeFirst / kPart, wholeEnd / kPart);
    check(ok && !ec && size > 0 && size < 4096, "many edits: a small file", err);
    check(end < 3 * first + kPart, "many edits: no slower");
    const auto right = [&](const Bytes& b, const UiScreen& want) {
        UiScreen r;
        UiScreenFile f;
        if (!f.read(b, r, err)) return false;
        screenStandInsRead(files, place, b, game, r);
        return r.standIns.size() == 1 && r.standIns[1].own == want.standIns.at(1).own && r.standIns[1].under == want.standIns.at(1).under && r.standIns[1].game && alike(r, want);
    };
    Bytes now;
    bool own1 = false;
    check(right(last, lastScreen) && files.restore(place, err) && files.read(place, now, own1, err) && now == older && right(now, olderScreen), "many edits: the stand-ins of the last version and of the one before", err);
    fs::remove_all(mod, ec);
}

int main(int argc, char** argv) {
    changes();
    damaged();
    texts();
    places();
    roles();
    manyEdits();
    if (argc > 1) game(argv[1]);
    for (int i = 2; i < argc; ++i) mod(argv[i]);
    std::printf("%s\n", bad ? "FAILED" : "all ok");
    return bad ? 1 : 0;
}
