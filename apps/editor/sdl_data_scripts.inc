// A mod's animation scripts: the menu beside an image's Iscript ID and the script's text in a pop-out (the model: core/data_scripts.inc).

static void sdlScriptDone(bool ok, const std::wstring& why, const std::wstring& done) {
    if (!ok) {
        const std::wstring text = tr(L"The script did not change: ") + why;
        return shellLogLine(text), setMessage(text);
    }
    setMessage(done);  // (first: an error of the save takes its place)
    dataSaved();
    gSdlDataForm.invalidate();
}

void dataScriptEdit(int id) {
    if (!dataScriptsOn()) return;
    ValuePopSpec spec;
    spec.type = "Text", spec.title = tr(L"Script") + (L" " + std::to_wstring(id)) + L"  \x00B7  " + dataScriptName(id);
    spec.code = true, spec.rows = 20, spec.problem = dataScriptCheck;
    if (const int n = dataScriptImages(id); n > 1) spec.help = tr(L"Images with this script: ") + std::to_wstring(n);
    spec.initial = dataExtras().scripts.text().script(id);
    std::erase(spec.initial, '\r');
    const std::string shown = spec.initial;
    std::string text;
    if (!shellEditValue(gSdlDataForm, {scale(24), scale(60), scale(680), scale(60)}, spec, text) || text == shown) return;
    std::wstring why;
    const bool ok = dataScriptSet(id, text, why);
    sdlScriptDone(ok, why, tr(L"The script is changed"));
}

void sdlScriptMenu(draw::Point at, int id) {
    std::vector<kit::MenuItem> items(2);
    items[0].label = tr(L"Edit script\x2026"), items[0].run = [id] { dataScriptEdit(id); };
    items[0].enabled = dataExtras().scripts.text().has(id);
    items[1].label = tr(L"Copy to new script"), items[1].enabled = items[0].enabled;
    items[1].tip = tr(L"This image gets a script of its own");
    items[1].run = [] {
        std::wstring why;
        const int to = dataScriptCopy(why);
        sdlScriptDone(to >= 0, why, tr(L"The image has the new script ") + std::to_wstring(to));
    };
    if (dataScriptChanged(id)) {
        items.emplace_back();
        items[2].label = tr(L"Reset script"), items[2].tip = tr(L"Reset to the game's script");
        items[2].run = [id] {
            std::wstring why;
            const bool ok = dataScriptReset(id, why);
            sdlScriptDone(ok, why, tr(L"The game's script again"));
        };
    }
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"Animation script");
}
