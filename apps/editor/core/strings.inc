// Text between the library's UTF-8 and the UI's wide strings (apps/common/text_codec.h: the same as Win32 gave).

// UTF-8 when the bytes are valid UTF-8, else the code page that the text reads as: Korean CP949 (the strings of Korean
// maps from before UTF-8) or Windows-1252.
std::wstring widen(const std::string& s) { return stardraft::text::widenLegacy(s); }
// An error or a warning of the core library, in the language in use.
std::wstring trMessage(const std::string& s) { return ::trMessage(widen(s)); }  // (::, as core_check.cpp has the core in a namespace)

std::string narrow(const std::wstring& w) { return stardraft::text::narrow(w); }
// A block's sentence in the language of the program, with its {values} where that language has them. It is one text in the
// language tables: translate it whole, before its values go in.
std::string trigSentence(const std::string& english) { return narrow(tr(widen(english))); }
// The text with a capital first letter, in any language (a sentence that starts with a {value} stays as it is).
std::string trigCapitalized(const std::string& s) {
    std::wstring w = widen(s);
    if (!w.empty()) w[0] = wchar_t(towupper(w[0]));
    return narrow(w);
}

// A name without the game's color codes: the canvas does not draw them ("A<04>rcher" shows as Archer). A line end is a space.
std::wstring withoutCodes(std::wstring t) {
    for (wchar_t& c : t)
        if (c == L'\t' || c == L'\n' || c == L'\r') c = L' ';
    std::erase_if(t, [](wchar_t c) { return c < 0x20; });
    return t;
}
// The text that a search looks at: as it shows, in lower case.
std::wstring searchText(std::wstring t) {
    t = withoutCodes(std::move(t));
    std::transform(t.begin(), t.end(), t.begin(), ::towlower);
    return t;
}

// A .dat field or section name as the UI shows it, in sentence case: "Target Acquisition Range" -> "Target acquisition
// range", "Cost & availability" -> "Cost and availability". The schema names stay as they are (code and tests use
// them). Abbreviations (AI, GRP, ID), names with capitals inside (StarEdit) and game names keep their capitals.
// On a Cosmonarchy map, a weapon's Damage Bonus is its Armor penetration.
bool cmbwArmorPen();  // (core/cmbw.inc)
std::wstring datLabel(const std::string& name, bool start = true) {
    if (name == "Damage Bonus" && cmbwArmorPen()) return start ? L"Armor penetration" : L"armor penetration";
    static const std::set<std::string> keep = {"Brood", "War", "Broodwar", "Staredit", "Iscript", "Terran", "Zerg", "Protoss"};
    std::string out, word;
    bool first = start;
    auto flush = [&] {
        if (word.empty()) return;
        bool plain = std::isupper(static_cast<unsigned char>(word[0])) != 0 && word.size() > 1;  // "Range", "Lift-Off"
        for (size_t i = 1; i < word.size() && plain; ++i)
            plain = std::islower(static_cast<unsigned char>(word[i])) || word[i] == '-' || word[i - 1] == '-';
        if (!first && plain && !keep.count(word))
            for (char& c : word) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (word == "&") word = "and";
        if (word == "Resarch") word = first ? "Research" : "research";
        out += word, word.clear(), first = false;
    };
    for (char c : name) {
        if (c == ' ') flush(), out += ' ';
        else word += c;
    }
    flush();
    return widen(out);
}

// A game text's bytes without its codes, its lines joined by a space (in the text's own encoding: a list's line).
std::string gameTextStripped(const std::string& bytes) {
    std::string t;
    for (const char ch : bytes)
        if (static_cast<unsigned char>(ch) >= 0x20 || ch == '\t') t += ch;
        else if (ch == '\n') t += ' ';
    return t;
}
// A game text in one line without its codes (a block's sentence, a list): the line ends as a mark.
std::wstring gameTextPlain(const std::string& bytes) {
    std::string t;
    for (const char ch : bytes)
        if (static_cast<unsigned char>(ch) >= 0x20 || ch == '\t') t += ch;
        else if (ch == '\n') t += '\x01';
    std::wstring w = widen(t), out;
    for (const wchar_t c : w) out += c == 1 ? std::wstring(L"  \x21B5  ") : std::wstring(1, c);
    return out;
}
