// The animation scripts of a mod in its Images tab (docs/spec/game-mods.md, SCR-72 to SCR-75; stardraft/iscript.h has the text
// and the files). They are an extra of the Data workspace (kExtraScripts): each change is an undo step and saves the files.

void dataScriptEdit(int id);  // the program's: the script's text in a pop-out, then dataScriptSet

bool dataScriptsOn() { return dataState().mod && dataExtras().scripts.loaded(); }

// The script is another one than the game's, and the game has one.
bool dataScriptChanged(int id) {
    const auto& s = dataExtras().scripts;
    return dataScriptsOn() && s.gameText().has(id) && s.text().script(id) != s.gameText().script(id);
}
// How many images have the script.
int dataScriptImages(int id) {
    int n = 0;
    for (int i = 0; i < datEntries("images"); ++i) n += datValue("images", "Iscript ID", i, -1) == id;
    return n;
}
// The text of a problem, with its line.
std::wstring dataScriptProblem(const std::vector<stardraft::iscript::Problem>& p) {
    if (p.empty()) return L"";
    return (p[0].line ? tr(L"Line") + (L" " + std::to_wstring(p[0].line)) + L": " : std::wstring()) + widen(p[0].text);
}
// What is wrong with a script's text (while it is typed): nothing of the other scripts.
std::wstring dataScriptCheck(const std::string& text) {
    std::vector<stardraft::iscript::Problem> p;
    Bytes out;
    stardraft::iscript::compile(text, dataExtras().scripts.plugin(), out, p);
    return dataScriptProblem(p);
}
// Writes the changed scripts (dataSaveChange makes the undo step). False: `why`, and they are as `was`: no image gets a script
// that the mod's files do not have.
bool dataScriptsWrite(const stardraft::iscript::Text& was, std::wstring& why) {
    std::string err;
    if (dataExtras().scripts.save(err)) return true;
    dataExtras().scripts.text() = was;
    return why = widen(err), false;
}
// A script's new text. False: `why`.
bool dataScriptSet(int id, const std::string& text, std::wstring& why) {
    std::vector<stardraft::iscript::Problem> p;
    auto& s = dataExtras().scripts;
    const stardraft::iscript::Text was = s.text();
    if (s.text().setScript(id, text, s.plugin(), p)) return dataScriptsWrite(was, why);
    why = dataScriptProblem(p);
    return false;
}
bool dataScriptReset(int id, std::wstring& why) { return dataScriptSet(id, dataExtras().scripts.gameText().script(id), why); }
// A new script with the code of the open image's, which the image then has. -1: `why`.
int dataScriptCopy(std::wstring& why) {
    DatTable* t = curTable();
    const DatField* f = datFieldNamed("images", "Iscript ID");
    const int entry = dataState().entry, from = datValue("images", "Iscript ID", entry, -1);
    auto& text = dataExtras().scripts.text();
    const stardraft::iscript::Text was = text;
    const int to = text.freeId();
    std::vector<stardraft::iscript::Problem> p;
    if (!t || t->schema().name != "images" || !f) return why = tr(L"The image cannot have a new script"), -1;
    if (!text.copyScript(from, to, narrow(dataScriptName(from)) + " (copy)", dataExtras().scripts.plugin(), p)) return why = std::wstring(tr(L"There is no room for a new script")) + L": " + dataScriptProblem(p), -1;
    if (!dataScriptsWrite(was, why)) return -1;
    dataRefCountsChanged();
    if (dataApplyValue(*t, *f, entry, uint32_t(to))) return to;
    std::wstring no;
    text = was, dataScriptsWrite(was, no), dataRefCountsChanged();
    return why = tr(L"The image cannot have a new script"), -1;
}
