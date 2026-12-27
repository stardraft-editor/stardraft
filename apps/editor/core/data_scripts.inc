// The animation scripts of a mod in its Images tab (docs/spec/game-mods.md, SCR-72 to SCR-75; stardraft/iscript.h has the text
// and the files). They are an extra of the Data workspace (kExtraScripts): each change is an undo step and saves the files.

void dataScriptEdit(int id);  // the program's: the script's text in a pop-out, then dataScriptSet

bool dataScriptsOn() { return dataState().mod && dataExtras().scripts.loaded(); }

// The scripts that are other ones than the game's, and the new ones.
const std::set<int>& dataScriptsChanged() {
    static std::set<int> changed;
    static int seen = -1;
    if (seen == dataState().edits) return changed;
    seen = dataState().edits, changed.clear();
    const auto& s = dataExtras().scripts;
    if (!dataScriptsOn() || s.text().text() == s.gameText().text()) return changed;
    for (const int id : s.text().ids())
        if (!s.gameText().has(id) || s.text().script(id) != s.gameText().script(id)) changed.insert(id);
    return changed;
}
// The script is another one than the game's, and the game has one.
bool dataScriptChanged(int id) { return dataScriptsOn() && dataExtras().scripts.gameText().has(id) && dataScriptsChanged().count(id); }
// The images that have the script.
const std::vector<int>& dataScriptImagesOf(int id) {
    static std::map<int, std::vector<int>> of;
    static int seen = -1;
    if (seen != dataState().edits) {
        seen = dataState().edits, of.clear();
        for (int i = 0; i < datEntries("images"); ++i)
            if (!datReserved("images", i)) of[datValue("images", "Iscript ID", i, -1)].push_back(i);
    }
    return of[id];
}
int dataScriptImages(int id) { return int(dataScriptImagesOf(id).size()); }
// The variables that the other scripts make (aice's commands).
stardraft::iscript::Variables dataScriptVariables(int id) { return dataExtras().scripts.plugin() ? dataExtras().scripts.text().variables(id) : stardraft::iscript::Variables(); }
// The text of a problem, with its line.
std::wstring dataScriptProblem(const std::vector<stardraft::iscript::Problem>& p) {
    if (p.empty()) return L"";
    return (p[0].line ? tr(L"Line") + (L" " + std::to_wstring(p[0].line)) + L": " : std::wstring()) + widen(p[0].text);
}
// What is wrong with the text of script `id` (while it is typed): nothing of the other scripts.
std::wstring dataScriptCheck(const std::string& text, int id) {
    std::vector<stardraft::iscript::Problem> p;
    Bytes out;
    const stardraft::iscript::Variables others = dataScriptVariables(id);
    stardraft::iscript::compile(text, dataExtras().scripts.plugin(), out, p, nullptr, &others);
    return dataScriptProblem(p);
}
// Writes the changed scripts (dataSaveChange makes the undo step). False: `why`, and they are as `was`: no image gets a script
// that the mod's files do not have.
bool dataScriptsWrite(const stardraft::iscript::Text& was, std::wstring& why) {
    std::string err;
    if (dataExtras().scripts.save(err)) return true;
    dataExtras().scripts.text() = was;
    return why = trMessage(err), false;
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
// A new script with the code of script `from` (dataSaveChange makes the undo step). -1: `why`.
int dataScriptAdd(int from, std::wstring& why) {
    auto& text = dataExtras().scripts.text();
    const stardraft::iscript::Text was = text;
    const int to = text.freeId();
    std::vector<stardraft::iscript::Problem> p;
    if (!text.copyScript(from, to, narrow(dataScriptName(from)) + " (copy)", dataExtras().scripts.plugin(), p)) return why = std::wstring(tr(L"Could not add an IScript")) + L": " + dataScriptProblem(p), -1;
    return dataScriptsWrite(was, why) ? to : -1;
}
// A new script with the code of the open image's, which the image then has. -1: `why`.
int dataScriptCopy(std::wstring& why) {
    DatTable* t = curTable();
    const DatField* f = datFieldNamed("images", "Iscript ID");
    const int entry = dataState().entry;
    const stardraft::iscript::Text was = dataExtras().scripts.text();
    if (!t || t->schema().name != "images" || !f) return why = tr(L"Could not change the image IScript"), -1;
    const int to = dataScriptAdd(datValue("images", "Iscript ID", entry, -1), why);
    if (to < 0) return -1;
    dataRefCountsChanged();
    if (dataApplyValue(*t, *f, entry, uint32_t(to))) return to;
    std::wstring no;
    dataExtras().scripts.text() = was, dataScriptsWrite(was, no), dataRefCountsChanged();
    return why = tr(L"Could not change the image IScript"), -1;
}
