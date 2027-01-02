#include "stardraft/msqc.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <set>

namespace stardraft {

const std::vector<std::string>& msqcKeys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> k;
        for (char c = 'A'; c <= 'Z'; ++c) k.push_back(std::string(1, c));
        for (char c = '0'; c <= '9'; ++c) k.push_back(std::string(1, c));
        for (int f = 1; f <= 12; ++f) k.push_back("F" + std::to_string(f));
        for (const char* n : {"SPACE", "ENTER", "ESC", "TAB", "BACK", "SHIFT", "LSHIFT", "RSHIFT", "LCTRL", "RCTRL", "LALT", "RALT", "LEFT", "UP", "RIGHT",
                              "DOWN", "INSERT", "DELETE", "HOME", "END", "PGUP", "PGDN", "CAPSLOCK", "NUMLOCK", "SCROLL", "PAUSE", "NUMPAD0", "NUMPAD1",
                              "NUMPAD2", "NUMPAD3", "NUMPAD4", "NUMPAD5", "NUMPAD6", "NUMPAD7", "NUMPAD8", "NUMPAD9", "NUMPAD*", "NUMPAD+", "NUMPAD-",
                              "NUMPAD.", "NUMPAD/", "`", "-", "=", "[", "]", "|", "SEMICOLON", "'", ",", ".", "/", "LWIN", "RWIN", "APPS"})
            k.push_back(n);
        return k;
    }();
    return keys;
}

const std::vector<MsqcKey>& msqcKeyList() {
    static const std::vector<MsqcKey> keys = [] {
        static const std::pair<const char*, std::pair<const char*, const char*>> symbols[] = {
            {"NUMPAD*", {"NUMPAD_MUL", "Numpad *"}}, {"NUMPAD+", {"NUMPAD_ADD", "Numpad +"}}, {"NUMPAD-", {"NUMPAD_SUB", "Numpad -"}},
            {"NUMPAD.", {"NUMPAD_DOT", "Numpad ."}}, {"NUMPAD/", {"NUMPAD_DIV", "Numpad /"}}, {"`", {"GRAVE", "`"}}, {"-", {"MINUS", "-"}},
            {"=", {"EQUALS", "="}}, {"[", {"LBRACKET", "["}}, {"]", {"RBRACKET", "]"}}, {"|", {"BACKSLASH", "\\"}}, {"'", {"QUOTE", "'"}},
            {",", {"COMMA", ","}}, {".", {"PERIOD", "."}}, {"/", {"SLASH", "/"}}, {"SEMICOLON", {"SEMICOLON", ";"}}};
        static const std::pair<const char*, const char*> labels[] = {
            {"SPACE", "Space"}, {"ENTER", "Enter"}, {"ESC", "Esc"}, {"TAB", "Tab"}, {"BACK", "Backspace"}, {"SHIFT", "Shift"}, {"LSHIFT", "Left Shift"},
            {"RSHIFT", "Right Shift"}, {"LCTRL", "Left Ctrl"}, {"RCTRL", "Right Ctrl"}, {"LALT", "Left Alt"}, {"RALT", "Right Alt"}, {"LEFT", "Left arrow"},
            {"UP", "Up arrow"}, {"RIGHT", "Right arrow"}, {"DOWN", "Down arrow"}, {"INSERT", "Insert"}, {"DELETE", "Delete"}, {"HOME", "Home"},
            {"END", "End"}, {"PGUP", "Page Up"}, {"PGDN", "Page Down"}, {"CAPSLOCK", "Caps Lock"}, {"NUMLOCK", "Num Lock"}, {"SCROLL", "Scroll Lock"},
            {"PAUSE", "Pause"}, {"LWIN", "Left Windows"}, {"RWIN", "Right Windows"}, {"APPS", "Menu"}};
        std::vector<MsqcKey> out;
        for (const auto& name : msqcKeys()) {
            MsqcKey k{name, name, name};
            for (const auto& [n, tl] : symbols)
                if (name == n) k.token = tl.first, k.label = tl.second;
            for (const auto& [n, l] : labels)
                if (name == n) k.label = l;
            if (name.rfind("NUMPAD", 0) == 0 && name.size() == 7) k.label = "Numpad " + name.substr(6);
            out.push_back(k);
        }
        return out;
    }();
    return keys;
}

namespace {
struct UsedInput {
    std::string kind, token;
    bool operator<(const UsedInput& o) const { return kind != o.kind ? kind < o.kind : token < o.token; }
};
// The names msqc_<kind>_<token> in the code, one of `kinds` each (the first that fits, then _ and the token's letters,
// digits and _; with `paren`, a ( right after the token), left to right, each after the one before: as a regular
// expression's matches, without one (std::regex took a large part of the check of a large trigger set).
std::set<UsedInput> usedNames(const std::string& code, std::initializer_list<const char*> kinds, bool paren) {
    std::set<UsedInput> out;
    auto tokenChar = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; };
    for (size_t at = code.find("msqc_"); at != std::string::npos; at = code.find("msqc_", at)) {
        const size_t k = at + 5;
        bool found = false;
        for (const char* kind : kinds) {
            const size_t n = std::char_traits<char>::length(kind);
            if (code.compare(k, n, kind) != 0 || k + n >= code.size() || code[k + n] != '_') continue;
            size_t end = k + n + 1;
            while (end < code.size() && tokenChar(code[end])) ++end;
            if (end == k + n + 1 || (paren && (end >= code.size() || code[end] != '('))) continue;
            out.insert({kind, code.substr(k + n + 1, end - (k + n + 1))});
            at = end + (paren ? 1 : 0), found = true;
            break;
        }
        if (!found) ++at;
    }
    return out;
}

std::set<UsedInput> usedInputs(const std::string& code) {
    return usedNames(code, {"KeyDown", "KeyUp", "KeyPress", "MouseDown", "MouseUp", "MousePress"}, false);
}
}  // namespace

namespace {
bool usesMouse(const std::string& code) { return code.find("msqc_MouseXNow") != std::string::npos || code.find("msqc_MouseYNow") != std::string::npos; }

// Whether each player has the chat open (msqc_ChatOpenNow).
bool usesChatOpen(const std::string& code) { return code.find("msqc_ChatOpenNow") != std::string::npos; }

// Keys and mouse buttons read on this computer only (msqc_Here_<token>, msqc_HereMouse_<L|R|M>): no network.
std::set<UsedInput> usedHere(const std::string& code) { return usedNames(code, {"Here", "HereMouse"}, true); }
}  // namespace

int msqcVirtualKey(const std::string& name) {
    // The plugin's KeyCodeDict (MSQC.py), for the keys msqcKeys() lists.
    static const std::pair<const char*, int> codes[] = {
        {"SPACE", 0x20}, {"ENTER", 0x0D}, {"ESC", 0x1B}, {"TAB", 0x09}, {"BACK", 0x08}, {"SHIFT", 0x10}, {"LSHIFT", 0xA0}, {"RSHIFT", 0xA1},
        {"LCTRL", 0x11}, {"RCTRL", 0x19}, {"LALT", 0x12}, {"RALT", 0x15}, {"LEFT", 0x25}, {"UP", 0x26}, {"RIGHT", 0x27}, {"DOWN", 0x28},
        {"INSERT", 0x2D}, {"DELETE", 0x2E}, {"HOME", 0x24}, {"END", 0x23}, {"PGUP", 0x21}, {"PGDN", 0x22}, {"CAPSLOCK", 0x14},
        {"NUMLOCK", 0x90}, {"SCROLL", 0x91}, {"PAUSE", 0x13}, {"NUMPAD*", 0x6A}, {"NUMPAD+", 0x6B}, {"NUMPAD-", 0x6D}, {"NUMPAD.", 0x6E},
        {"NUMPAD/", 0x6F}, {"`", 0xC0}, {"-", 0xBD}, {"=", 0xBB}, {"[", 0xDB}, {"]", 0xDD}, {"|", 0xDC}, {"SEMICOLON", 0xBA}, {"'", 0xDE},
        {",", 0xBC}, {".", 0xBE}, {"/", 0xBF}, {"LWIN", 0x5B}, {"RWIN", 0x5C}, {"APPS", 0x5D}};
    if (name.size() == 1 && ((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= '0' && name[0] <= '9'))) return name[0];
    if (name.size() >= 2 && name[0] == 'F' && std::isdigit(static_cast<unsigned char>(name[1]))) {
        const int f = std::atoi(name.c_str() + 1);
        if (f >= 1 && f <= 24) return 0x6F + f;
    }
    if (name.rfind("NUMPAD", 0) == 0 && name.size() == 7 && std::isdigit(static_cast<unsigned char>(name[6]))) return 0x60 + (name[6] - '0');
    for (const auto& [n, c] : codes)
        if (name == n) return c;
    return -1;
}

namespace {
// The game's key states (a byte per virtual key at 0x596A18, not while the player types in the chat: 0x68C144) and mouse
// buttons (0x6CDDC0: left 2, right 8, middle 32) on this computer, as a condition; empty: no such key or button.
std::string downHere(bool key, const std::string& token) {
    char cond[160] = "";
    if (key) {
        std::string name = token;
        for (const auto& k : msqcKeyList())
            if (k.token == token) name = k.name;
        const int vk = msqcVirtualKey(name);
        if (vk < 0) return {};
        std::snprintf(cond, sizeof cond, "MemoryX(0x%06X, Exactly, 0x%X, 0x%X) && Memory(0x68C144, Exactly, 0)", 0x596A18 + (vk & ~3), 1u << (8 * (vk & 3)),
                      1u << (8 * (vk & 3)));
    } else {
        const int bit = token == "L" ? 2 : token == "R" ? 8 : token == "M" ? 32 : 0;
        if (!bit) return {};
        std::snprintf(cond, sizeof cond, "MemoryX(0x6CDDC0, Exactly, %d, %d)", bit, bit);
    }
    return cond;
}
bool isHeld(const UsedInput& u) { return u.kind == "KeyPress" || u.kind == "MousePress"; }
constexpr size_t kHeldBits = 16;  // held inputs in one value (MSQC sends 20 bits on a 64 x 64 map)
}  // namespace

// What the plugin fills is an EUDArray(8), not a PVariable: the plugin knows a PVariable by the type of Player 1's own
// list, which is no list when Player 1 is not a human ("name 'msqc_...' is not defined": the build stops).
std::string msqcDeclarations(const std::string& code) {
    const auto used = usedInputs(code);
    const auto here = usedHere(code);
    const bool mouse = usesMouse(code), chatOpen = usesChatOpen(code);
    if (used.empty() && !mouse && !chatOpen && here.empty()) return {};
    std::string o;
    for (const auto& u : here) {
        const std::string cond = downHere(u.kind == "Here", u.token);
        if (cond.empty()) continue;
        o += "function msqc_" + u.kind + "_" + u.token + "() {  // this computer only\n    if (" + cond + ") return 1;\n    return 0;\n}\n";
    }
    if (mouse) {
        // Each player's own mouse on the map (screen place + mouse place), and whether it moved since the last cycle;
        // MSQC sends it when it moved (as x, y), and the place each player had last is kept.
        o += "var msqc_localMouseX = 0;\nvar msqc_localMouseY = 0;\nvar msqc_moved = 0;\n"
             "const msqc_MouseX = EUDArray(8);\nconst msqc_MouseY = EUDArray(8);\n"
             "const msqc_MouseXNow = PVariable();\nconst msqc_MouseYNow = PVariable();\n";
        for (const char* n : {"msqc_localMouseX", "msqc_localMouseY", "msqc_moved", "msqc_MouseX", "msqc_MouseY"})
            o += std::string("const _ns_") + n + " = EUDRegisterObjectToNamespace(\"" + n + "\", " + n + ");\n";
        o += "function msqc_measureMouse() {  // before MSQC sends: this player's mouse on the map\n"
             "    const x = dwread_epd(EPD(0x62848C)) + dwread_epd(EPD(0x6CDDC4));\n"
             "    const y = dwread_epd(EPD(0x6284A8)) + dwread_epd(EPD(0x6CDDC8));\n"
             "    if (x != msqc_localMouseX || y != msqc_localMouseY) { msqc_moved = 1; } else { msqc_moved = 0; }\n"
             "    msqc_localMouseX = x;\n    msqc_localMouseY = y;\n}\n"
             "function msqc_keepMouse() {  // what MSQC received this cycle (-1: nothing): each player's last place\n"
             "    for (var p = 0; p < 8; p++) {\n"
             "        if (msqc_MouseX[p] != -1) { msqc_MouseXNow[p] = msqc_MouseX[p]; msqc_MouseYNow[p] = msqc_MouseY[p]; }\n"
             "    }\n}\n";
    }
    if (chatOpen) {
        // MSQC's arrays are empty in the cycles in which no command arrives, also while a key is held: with a line for each
        // cycle, "not open" would be true for moments while the player types. So each player's last state is kept, and a
        // computer sends its own (1 open, 0 not) until it has arrived.
        o += "var msqc_chatOpenLocal = 0;\nvar msqc_chatOpenSend = 0;\nconst msqc_chatOpenRecv = EUDArray(8);\nconst msqc_ChatOpenNow = EUDArray(8);\n";
        for (const char* n : {"msqc_chatOpenLocal", "msqc_chatOpenSend", "msqc_chatOpenRecv"})
            o += std::string("const _ns_") + n + " = EUDRegisterObjectToNamespace(\"" + n + "\", " + n + ");\n";
        o += "function msqc_measureChat() {  // before MSQC sends: is this player's chat open\n"
             "    const p = getuserplayerid();\n"
             "    msqc_chatOpenLocal = 0;\n    msqc_chatOpenSend = 0;\n"
             "    if (Memory(0x68C144, AtLeast, 1)) msqc_chatOpenLocal = 1;\n"
             "    if (p < 8) {  // (not an observer)\n        if (msqc_ChatOpenNow[p] != msqc_chatOpenLocal) msqc_chatOpenSend = 1;\n    }\n}\n"
             "function msqc_keepChat() {  // what MSQC received this cycle (-1: nothing): each player's last state\n"
             "    for (var p = 0; p < 8; p++) {\n"
             "        if (playerexist(p)) {\n            if (msqc_chatOpenRecv[p] != -1) msqc_ChatOpenNow[p] = msqc_chatOpenRecv[p];\n"
             "        } else {\n            msqc_ChatOpenNow[p] = 0;  // the player left\n        }\n"
             "    }\n}\n";
    }
    // Keys and buttons that are held: kept per player and sent when they change, as the chat state is, 16 in one value. A
    // short press is sent until it has arrived, also when it is over (msqc_heldTap): each press is true for a cycle or more.
    std::vector<UsedInput> held;
    for (const auto& u : used)
        if (isHeld(u)) held.push_back(u);
    std::string measure, keep, clear;
    for (size_t at = 0; at < held.size(); at += kHeldBits) {
        const std::string n = std::to_string(at / kHeldBits + 1);
        o += "var msqc_heldLocal" + n + " = 0;\nvar msqc_heldSend" + n + " = 0;\nvar msqc_heldTap" + n + " = 0;\nconst msqc_heldRecv" + n +
             " = EUDArray(8);\nconst msqc_heldNow" + n + " = EUDArray(8);\n";
        for (const char* part : {"Local", "Send", "Recv"})
            o += std::string("const _ns_msqc_held") + part + n + " = EUDRegisterObjectToNamespace(\"msqc_held" + part + n + "\", msqc_held" + part + n + ");\n";
        std::string down, set;
        for (size_t i = at; i < std::min(held.size(), at + kHeldBits); ++i) {
            const std::string v = "msqc_" + held[i].kind + "_" + held[i].token, bit = std::to_string(1u << (i - at));
            const std::string cond = downHere(held[i].kind == "KeyPress", held[i].token);
            o += "const " + v + " = EUDArray(8);\n";
            if (!cond.empty()) down += "    if (" + cond + ") down" + n + " += " + bit + ";\n";
            set += "    if (state & " + bit + ") { " + v + "[p] = 1; } else { " + v + "[p] = 0; }\n";
        }
        o += "function msqc_setHeld" + n + "(p, state) {\n    msqc_heldNow" + n + "[p] = state;\n" + set + "}\n";
        measure += "    var down" + n + " = 0;\n" + down + "    msqc_heldSend" + n + " = 0;\n    if (p < 8) {  // (not an observer)\n        const now" + n + " = msqc_heldNow" + n +
                   "[p];\n        msqc_heldTap" + n + " = (msqc_heldTap" + n + " | down" + n + ") & ~now" + n + ";\n        msqc_heldLocal" + n + " = down" + n + " | msqc_heldTap" + n +
                   ";\n        if (msqc_heldLocal" + n + " != now" + n + ") msqc_heldSend" + n + " = 1;\n    }\n";
        keep += "            if (msqc_heldRecv" + n + "[p] != -1 && msqc_heldRecv" + n + "[p] != msqc_heldNow" + n + "[p]) msqc_setHeld" + n + "(p, msqc_heldRecv" + n + "[p]);\n";
        clear += "            if (msqc_heldNow" + n + "[p] != 0) msqc_setHeld" + n + "(p, 0);\n";
    }
    if (!held.empty())
        o += "function msqc_measureHeld() {  // before MSQC sends: what this player holds down\n    const p = getuserplayerid();\n" + measure +
             "}\nfunction msqc_keepHeld() {  // what MSQC received this cycle (-1: nothing): what each player holds down\n    for (var p = 0; p < 8; p++) {\n"
             "        if (playerexist(p)) {\n" + keep + "        } else {  // the player left\n" + clear + "        }\n    }\n}\n";
    for (const auto& u : used) {
        if (isHeld(u)) continue;
        const std::string v = "msqc_" + u.kind + "_" + u.token;
        o += "const " + v + " = EUDArray(8);\nconst _ns_" + v + " = EUDRegisterObjectToNamespace(\"" + v + "\", " + v + ");\n";
    }
    o += "function msqc_player(p) {  // CurrentPlayer as the player it is\n    if (p == 13) return getcurpl();\n    return p;\n}\n";
    return o;
}

std::vector<std::string> msqcLinesFor(const std::string& code) {
    std::vector<std::string> out;
    for (const auto& u : usedInputs(code)) {
        if (isHeld(u)) continue;
        std::string name = u.token;
        for (const auto& k : msqcKeyList())
            if (k.token == u.token) name = k.name;
        const bool key = u.kind.rfind("Key", 0) == 0;
        out.push_back(u.kind + "(" + name + ")" + (key ? "; NotTyping" : "") + " : msqc_" + u.kind + "_" + u.token + ", 1");
    }
    if (usesMouse(code)) out.push_back("msqc_moved.Exactly(1); xy, msqc_localMouseX, msqc_localMouseY : msqc_MouseX, msqc_MouseY");
    for (int k = 1; code.find("var msqc_heldLocal" + std::to_string(k) + " ") != std::string::npos; ++k) {  // keys and buttons that are held
        const std::string n = std::to_string(k);
        out.push_back("msqc_heldSend" + n + ".Exactly(1); val, msqc_heldLocal" + n + " : msqc_heldRecv" + n);
    }
    if (usesChatOpen(code)) out.push_back("msqc_chatOpenSend.Exactly(1); val, msqc_chatOpenLocal : msqc_chatOpenRecv");
    // The chat blocks: which texts the line that this computer's player typed in the last cycle fits, and the numbers after
    // a text (a cycle with nothing new gives -1), to each player's place.
    for (int k = 1; code.find("var msqc_chatSent" + std::to_string(k) + " ") != std::string::npos; ++k)
        out.push_back("msqc_chatSent" + std::to_string(k) + ".Exactly(1) : msqc_Chat" + std::to_string(k) + ", 1");
    for (int k = 1; code.find("var msqc_chatNumSent" + std::to_string(k) + " ") != std::string::npos; ++k) {
        const std::string n = std::to_string(k);
        out.push_back("msqc_chatNumSend" + n + ".Exactly(1); val, msqc_chatNumSent" + n + " : msqc_ChatNum" + n);
    }
    if (code.find("var msqc_menu_local") != std::string::npos)  // the text menus: the line that this computer's player clicked
        out.push_back("msqc_menu_send.Exactly(1); val, msqc_menu_local : msqc_menu_recv");
    if (code.find("var msqc_card_local") != std::string::npos)  // the command cards: the button that this computer's player clicked
        out.push_back("msqc_card_send.Exactly(1); val, msqc_card_local : msqc_card_recv");
    if (code.find("var msqc_draw_local") != std::string::npos)  // the drawings: the button that this computer's player clicked
        out.push_back("msqc_draw_send.Exactly(1); val, msqc_draw_local : msqc_draw_recv");
    for (int k = 1; code.find("var msqc_share" + std::to_string(k) + "_local") != std::string::npos; ++k) {
        const std::string s = "msqc_share" + std::to_string(k);
        out.push_back(s + "_send.Exactly(1); xy, " + s + "_local : " + s + "_recv");
    }
    return out;
}

bool msqcGeneratedLine(const std::string& line) {
    const size_t colon = line.find(':');
    return colon != std::string::npos && line.find("msqc_", colon) != std::string::npos;
}

std::vector<std::string> msqcSection(const std::vector<std::string>& had, const std::string& code) {
    static const std::string debugOff = "QCDebug : false";
    std::vector<std::string> out;
    bool ownDebug = false;
    for (const auto& l : had) {
        if (msqcGeneratedLine(l) || l == debugOff) continue;
        std::string key = l.substr(0, l.find_first_of(":="));
        key.erase(0, key.find_first_not_of(" \t"));
        key.erase(key.find_last_not_of(" \t") + 1);
        ownDebug |= key == "QCDebug" || key == "QCSafety";
        out.push_back(l);
    }
    for (const auto& l : msqcLinesFor(code)) out.push_back(l);
    if (!out.empty() && !ownDebug) out.insert(out.begin(), debugOff);
    return out;
}

}  // namespace stardraft
