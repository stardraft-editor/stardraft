#include "stardraft/trigger_menus.h"

#include <algorithm>

#include "json.h"
#include "stardraft/triggers.h"

namespace stardraft {

int menuAlign(const std::string& text) {
    int align = 0;
    for (const char ch : text)
        if (ch == 0x12 || ch == 0x13) align = ch == 0x13 ? 1 : 2;
    return align;
}

MenuSpan menuSpan(const std::string& text) {
    int w = 0;
    for (const TriggerTextPart& p : triggerTextParts(text)) {
        if (p.kind != TriggerTextPart::Kind::Words) {
            if (p.format != "c") w += 60;  // (a value: how long it gets is not known)
            continue;
        }
        for (const char c : p.text) {
            const unsigned char ch = static_cast<unsigned char>(c);
            if (ch >= 0xC0) w += 16;  // (the first byte of a letter that is not ASCII)
            else if (ch >= 0x20 && ch < 0x80) w += ch == 'W' || ch == 'M' || ch == '@' || ch == 'm' || ch == 'w' ? 11 : 8;
        }
    }
    const int align = menuAlign(text), half = w / 2 + 12;
    // The game's screen is 853 pixels wide in HD on a wide screen, else 640.
    if (align == 1) return {std::max(0, 320 - half), 427 + half};
    if (align == 2) return {std::max(0, 640 - w - 24), 853};
    return {0, kMenuLeft + w + 12};
}

namespace {
// The line in one color: without its own color codes (a player's color stays).
std::string inColor(const std::string& format, char color) {
    std::string align, rest;
    for (const char ch : format) {
        if (ch == 0x12 || ch == 0x13) align = std::string(1, ch);
        else if (static_cast<unsigned char>(ch) >= 0x20 || ch == '\t') rest += ch;
    }
    return align + color + rest;
}
bool allInColor(const std::string& format, char color) {
    bool now = false;
    for (const char ch : format) {
        if (static_cast<unsigned char>(ch) >= 0x20) {
            if (!now && ch != ' ') return false;
        } else if (ch != 0x12 && ch != 0x13 && ch != '\t') {
            now = ch == color;
        }
    }
    return true;
}
}  // namespace

MenuCode menuCode(const std::vector<MenuDecl>& menus) {
    MenuCode out;
    out.declarations =
        "// Text menus (euddraft's MSQC plugin sends the line that a player clicks to every player)\n"
        "const sd_menuOpen = PVariable();  // the menu that each player sees: its number, or 0\n"
        "function sd_menuShow(p, m) {  // (0: hides the menu)\n"
        "    if (sd_menuOpen[p] == m) return;\n"
        "    sd_menuOpen[p] = m;\n"
        "    const cp = getcurpl();\n    setcurpl(p);\n    sd_clearMessages();\n    setcurpl(cp);\n}\n";
    if (menus.empty()) return out;
    out.declarations +=
        "var sd_menuHeld = 0;  // this computer only: the left mouse button is down, and whether it went down in this cycle\n"
        "var sd_menuPress = 0;\n"
        "var msqc_menu_local = 0;\nvar msqc_menu_send = 0;\nconst msqc_menu_recv = EUDArray(8);\n";  // (EUDArray: msqc.cpp)
    for (const char* n : {"msqc_menu_local", "msqc_menu_send", "msqc_menu_recv"})
        out.declarations += std::string("const _ns_") + n + " = EUDRegisterObjectToNamespace(\"" + n + "\", " + n + ");\n";
    const std::string top = std::to_string(kMenuTop), bottom = std::to_string(kMenuTop + kMenuLineH * TriggerVariable::kMenuLines);
    out.declarations += "function sd_menuLine() {  // this computer only: the message line under the mouse, from 1 (0: none)\n"
                        "    const y = dwread_epd(EPD(0x6CDDC8));\n"
                        "    if (y < " + top + " || y >= " + bottom + ") return 0;\n    return (y - " + top + ") / " + std::to_string(kMenuLineH) + " + 1;\n}\n";
    std::string open;
    for (size_t m = 0; m < menus.size(); ++m) {
        const MenuDecl& menu = menus[m];
        const std::string number = std::to_string(m + 1);
        std::string can, click, over, show;
        unsigned always = 0;
        for (size_t k = 0; k < menu.lines.size() && k < size_t(TriggerVariable::kMenuLines); ++k) {
            const MenuLine& l = menu.lines[k];
            if (l.format.empty()) continue;
            const std::string line = std::to_string(k + 1), bit = std::to_string(1u << k), at = "printAt(" + std::to_string(k) + ", ";
            const auto print = [&](const std::string& format) { return at + quote(format) + l.values + ");\n"; };
            for (size_t a = 0; a < l.before.size();) {
                const size_t end = l.before.find('\n', a);
                show += "    " + l.before.substr(a, end - a) + "\n";
                a = end == std::string::npos ? l.before.size() : end + 1;
            }
            if (l.action.empty()) {
                show += "    " + print(l.format);
                continue;
            }
            if (l.condition.empty()) always |= 1u << k;
            else can += "    if (" + l.condition + ") can += " + bit + ";\n";
            const std::string test = "(can & " + bit + ") != 0";
            click += std::string(click.empty() ? "    " : " else ") + "if (click == " + std::to_string((m + 1) * 16 + k + 1) + (l.condition.empty() ? "" : " && " + test) + ") {\n        " +
                     l.action + "();\n    }";
            over += "        if (line == " + line + (l.condition.empty() ? "" : " && " + test) + (l.span.left ? " && x >= " + std::to_string(l.span.left) : "") + " && x < " +
                    std::to_string(l.span.right) + ") over = " + line + ";\n";
            show += "    if (over == " + line + ") " + print(inColor(l.format, allInColor(l.format, 0x07) ? 0x04 : 0x07));
            if (!l.condition.empty()) show += "    else if ((can & " + bit + ") == 0) " + print(inColor(l.format, 0x05));
            show += "    else " + print(l.format);
        }
        std::string f = menu.comment + "function " + menu.function + "(p) {  // " + menu.name + ", for player p (the current player)\n";
        if (!click.empty()) {
            if (!can.empty()) f += "    var can = " + std::to_string(always) + ";  // the lines that can be clicked now\n" + can;
            f += "    const click = msqc_menu_recv[p];\n" + click + "\n    if (sd_menuOpen[p] != " + number + ") return;\n"
                 "    var over = 0;\n    if (p == getuserplayerid()) {  // this computer only: the line under the mouse\n"
                 "        const line = sd_menuLine();\n        const x = dwread_epd(EPD(0x6CDDC4));\n" + over +
                 "        if (over != 0 && sd_menuPress == 1) {\n            msqc_menu_local = " + std::to_string((m + 1) * 16) + " + over;\n            msqc_menu_send = 1;\n        }\n    }\n";
        }
        out.functions += f + show + "}\n\n";
        open += std::string(open.empty() ? "            " : " else ") + "if (open == " + number + ") {\n                " + menu.function + "(p);\n            }";
    }
    out.cycle = "    // Text menus\n    msqc_menu_send = 0;\n    sd_menuPress = 0;\n"
                "    if (MemoryX(0x6CDDC0, Exactly, 2, 2)) {  // the left mouse button, on this computer\n"
                "        if (sd_menuHeld == 0) sd_menuPress = 1;\n        sd_menuHeld = 1;\n    } else {\n        sd_menuHeld = 0;\n    }\n"
                "    const sd_menuCp = getcurpl();\n    for (var p = 0; p < 8; p++) {\n        const open = sd_menuOpen[p];\n        if (open != 0) {\n            setcurpl(p);\n" + open +
                "\n        }\n    }\n    setcurpl(sd_menuCp);\n";
    return out;
}

}  // namespace stardraft
