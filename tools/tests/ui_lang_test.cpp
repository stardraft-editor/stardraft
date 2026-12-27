// The translation of the core library's messages, which have values in them (apps/editor/ui_lang.h: trMessage), and the
// marks of the translation tables: every value of a translation is a value of its English text.
#include <cstdio>
#include <string>

#include "../../apps/editor/ui_lang.h"

namespace {
int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) ++failures, std::printf("FAIL: %s\n", what.c_str());
}

// The marks of a text as bits: <1> or <t1> is bit 1.
unsigned marksOf(std::wstring_view s) {
    unsigned bits = 0;
    for (size_t at = s.find(L'<'); at != s.npos; at = s.find(L'<', at + 1))
        if (const size_t n = messageMark(s, at)) bits |= 1u << (s[at + n - 2] - L'0');
    return bits;
}
}  // namespace

int main() {
    check(trMessage(L"The map has no location 12") == L"The map has no location 12", "English stays as it is");
    for (const UiLang lang : {UiLang::Korean, UiLang::Spanish, UiLang::Russian, UiLang::Chinese, UiLang::French, UiLang::Portuguese, UiLang::German})
        for (const auto& [en, text] : uiTable(lang))
            check((marksOf(text) & ~marksOf(en)) == 0, "language " + std::to_string(int(lang)) + ": a translation has a value that is not in \"" + std::string(en.begin(), en.end()) + "\"");

    gUiLang = UiLang::German;  // (one language only: the program chooses it once, at the start)
    check(trMessage(L"The map has no location 12") == L"Die Karte hat keinen Ort 12", "one value");
    check(trMessage(L"Use a value from 0 to 5") == L"Verwenden Sie einen Wert von 0 bis 5", "two values");
    check(trMessage(L"Could not open a.scx. The file does not exist") == L"a.scx konnte nicht ge\u00F6ffnet werden. Die Datei existiert nicht", "the pattern with the most fixed text");
    check(trMessage(L"AI scripts: aiscripts.json is not valid") == L"KI-Skripte: aiscripts.json ist nicht g\u00FCltig", "a message in a message");
    check(trMessage(L"line : a text with no end quote") == L"line : a text with no end quote", "a pattern needs its value");
    check(trMessage(L"A text of nobody") == L"A text of nobody", "an unknown message stays as it is");

    std::printf(failures ? "ui_lang_test: %d failures\n" : "ui_lang_test: all passed\n", failures);
    return failures ? 1 : 0;
}
