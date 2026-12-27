// The text of the open script at the right of the IScript tab (docs/spec/game-mods.md, SCR-95 to SCR-97): typed over, checked while it is
// typed, and compiled into the mod. The steps' table and this text show the same script; sdl_data_scripts.inc has the table.

// The colors of a script's text: comments, labels, the header's words, commands and numbers.
inline std::vector<stardraft::kit::Span> scriptTextSpans(std::wstring_view t, bool light) {
    const ScriptColors col = epScriptColors(light);
    std::vector<stardraft::kit::Span> out;
    const auto space = [](wchar_t c) { return c == L' ' || c == L'\t'; };
    for (size_t i = 0; i < t.size();) {
        const size_t end = std::min(t.size(), t.find(L'\n', i));
        bool first = true;
        while (i < end) {
            if (space(t[i])) {
                ++i;
                continue;
            }
            if (t[i] == L'#') {
                out.push_back({i, end - i, col.comment, false}), i = end;
                break;
            }
            size_t e = i;
            while (e < end && !space(t[e]) && t[e] != L'#') ++e;
            const std::wstring_view word = t.substr(i, e - i);
            const bool number = (word[0] >= L'0' && word[0] <= L'9') || word[0] == L'-';
            out.push_back({i, e - i, word.back() == L':' ? col.declare : word[0] == L'.' ? col.control : number ? col.number : first ? col.call : col.type, false});
            first = false, i = e;
        }
        i = end + 1;
    }
    return out;
}

class SdlScriptTextPane final : public draw::View {
public:
    SdlScriptTextPane() {
        add(text_, {0, 0, 0, 0}), add(revert_, {0, 0, 0, 0}), add(compile_, {0, 0, 0, 0});
        text_.colors = [](const std::wstring& t) { return scriptTextSpans(t, gLightTheme); };
        revert_.setText(L"Revert"), revert_.onClick = [this] { revert(); };
        compile_.setText(L"Compile"), compile_.setTip(L"Check the text and save it in the mod (Ctrl+Enter)");
        compile_.setTone(stardraft::kit::Tone::Primary), compile_.onClick = [this] { compile(); };
        text_.field().onChange = [this] { typed(); };
        text_.field().onEnter = [this] { compile(); };  // (Ctrl+Enter)
    }
    bool changed() const { return changed_; }
    stardraft::kit::TextField& field() { return text_.field(); }
    std::string state() const {
        return "script text " + std::to_string(id_) + ": " + (changed_ ? "changed" : "saved") + ", error line " + std::to_string(text_.errorLine) + ", marked " +
               std::to_string(text_.markFrom) + ", \"" + narrow(text_.note()) + "\"";
    }
    // The open script, and the line of the selected step (from 1; 0: none). A changed text stays until Compile or Revert.
    void refresh(int id, int line) {
        const stardraft::GameMod* mod = dataState().mod;
        if (id != id_ || !mod || mod->folder() != folder_) {
            stopTimer();
            id_ = id, edits_ = -1, changed_ = false, line_ = -1, folder_ = mod ? mod->folder() : fs::path();
            told_.clear();
        }
        if (edits_ != dataState().edits && !changed_) {
            const bool opened = edits_ == -1;
            edits_ = dataState().edits, base_ = shown(id), key_ = keyOf(id);
            text_.field().setReadOnly(narrow(widen(raw(id))) != raw(id));
            std::wstring now = base_;
            if (opened)
                if (std::wstring kept; keptText(kept, key_)) now = kept;  // (a text that did not compile, from before)
            if (now != text_.field().text()) {
                const size_t caret = opened ? 0 : std::min(text_.field().model().caret(), now.size());
                const int top = opened || text_.field().lineHeight() <= 0 ? 0 : text_.field().scrollY() / text_.field().lineHeight();
                quiet_ = true, text_.field().setText(now), quiet_ = false;
                text_.field().model().setCaret(caret), text_.field().scrollToLine(size_t(std::max(0, top)));
            }
            changed_ = now != base_, line_ = -1;
            check(), sync();
        }
        if (!changed_ && line != line_) {
            line_ = line, text_.markFrom = line, text_.markTo = line ? line : -1;
            if (line && !text_.field().hasFocus()) text_.goToLine(line, false);
            text_.invalidate();
        }
    }
    // The text goes into the mod. False: it has a problem, which the line under it shows. `asked`: by the user, who can also replace
    // a script that changed since the text began; else the text stays.
    bool compile(bool asked = true) {
        stopTimer();
        if (!changed_) return true;
        const stardraft::GameMod* mod = dataState().mod;
        if (dataState().datTab != scriptsTab() || dataState().entry != id_ || !dataScriptsOn() || !mod || mod->folder() != folder_) return false;
        if (std::string now = keyOf(id_); now != key_ && (!asked || now != told_)) {  // (a step, or another program, changed it since)
            if (asked) told_ = std::move(now), text_.setNote(tr(L"The steps changed after you started. Compile again to replace them."), true);
            return false;
        }
        if (!check()) return false;
        std::wstring why;
        changed_ = false;  // (the save asks for the typed values)
        const bool ok = dataScriptSet(id_, narrow(text_.field().text()), why);
        if (!ok) changed_ = true, text_.setNote(why, true);
        else edits_ = -2, line_ = -1, told_.clear(), forgetKept();
        sdlScriptDone(ok, why, tr(L"Changed the IScript"));
        sync();
        return ok;
    }
    // Another script, tab or program comes: a text with no problem goes in, the other one is kept in the mod's own folder.
    void leave() {
        if (!changed_ || busy_ || id_ < 0 || folder_.empty()) return;
        busy_ = true;
        if (compile(false)) {
            sdlScriptStepNone();  // (the steps can have other places now)
        } else {
            std::string err;
            std::error_code ec;
            fs::create_directories(keptFile().parent_path(), ec);
            if (!stardraft::mod_plugins::writeText(keptFile(), key_ + "\n" + narrow(text_.field().text()), err)) shellLogError(trMessage(err));
        }
        busy_ = false;
    }
    void revert() {
        stopTimer(), forgetKept();
        changed_ = false, edits_ = -2, line_ = -1, told_.clear();
        refresh(id_, 0), sync();
        gSdlDataForm.invalidate();
        text_.field().focus();
    }
    void resized() override {
        const int w = width(), h = height(), pad = scale(8), bh = scale(28), bw = scale(90), top = scale(42);
        text_.noteRoom = changed_ ? 2 * bw + 2 * pad : 0;
        text_.setFrame({pad, top, std::max(pad, w - pad), std::max(top, h - pad)});
        text_.resized();
        const int y = h - pad - bh - scale(6);
        compile_.setFrame({w - pad - bw, y, w - pad, y + bh}), revert_.setFrame({w - 2 * pad - 2 * bw, y, w - 2 * pad - bw, y + bh});
        compile_.setVisible(changed_), revert_.setVisible(changed_);
    }
    void paint(draw::Canvas& c) override {
        kitpaint::drawSidePanel(c, {0, 0, width(), height()});
        c.text({scale(14), scale(12), width() - scale(10), scale(34)}, L"Text", kText, draw::kMiddle);
    }
    // The left edge: the pane's width.
    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        if (e.kind == MouseKind::Down && e.button == 0 && e.pt.x < scale(6)) {
            grab_ = true;
            if (auto* h = host()) h->capture(*this, true);
            return true;
        }
        if (e.kind == MouseKind::Move && grab_) {
            const int was = gDock.scriptTextW;
            gDock.scriptTextW = std::clamp(was - e.pt.x * 96 / int(shellDpi()), 260, 900);
            if (was != gDock.scriptTextW) gSdlDataWorkspace.relayout();
            return true;
        }
        if (e.kind == MouseKind::Up && grab_) {
            grab_ = false, saveDock();
            if (auto* h = host()) h->capture(*this, false);
            return true;
        }
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override { return grab_ || pt.x < scale(6) ? draw::Cursor::SizeWE : draw::Cursor::Arrow; }

private:
    static std::string raw(int id) {
        std::string s = dataExtras().scripts.text().script(id);
        std::erase(s, '\r');
        return s;
    }
    static std::wstring shown(int id) { return widen(raw(id)); }
    // Tells one text of a script from another (FNV-1a), also after a restart.
    static std::string keyOf(int id) {
        uint64_t h = 14695981039346656037u;
        for (const unsigned char ch : raw(id)) h = (h ^ ch) * 1099511628211u;
        return "# from " + std::to_string(h);
    }
    fs::path keptFile() const { return folder_ / ".stardraft" / ("iscript-" + std::to_string(id_) + ".draft.txt"); }
    // Its first line is the key of the script that it began with.
    bool keptText(std::wstring& out, std::string& key) const {
        std::ifstream in(keptFile(), std::ios::binary);
        if (!in) return false;
        std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::erase(s, '\r');
        const size_t line = s.find('\n');
        if (line == std::string::npos) return false;
        return key = s.substr(0, line), out = widen(s.substr(line + 1)), true;
    }
    void forgetKept() const {
        std::error_code ec;
        fs::remove(keptFile(), ec);
    }
    bool check() {
        std::vector<stardraft::iscript::Problem> p;
        Bytes out;
        const stardraft::iscript::Variables others = changed_ ? dataScriptVariables(id_) : stardraft::iscript::Variables();
        if (changed_) stardraft::iscript::compile(narrow(text_.field().text()), dataExtras().scripts.plugin(), out, p, nullptr, &others);
        text_.errorLine = p.empty() ? 0 : p[0].line;
        text_.setNote(!p.empty() ? dataScriptProblem(p) : changed_ ? tr(L"No errors") : std::wstring(), !p.empty());
        text_.invalidate();
        return p.empty();
    }
    void typed() {
        if (quiet_) return;
        changed_ = text_.field().text() != base_;
        if (changed_) text_.markFrom = 0, text_.markTo = -1;
        else forgetKept(), edits_ = -2, line_ = -1;
        sync(), stopTimer();
        if (draw::Host* h = host()) timerHost_ = h, timer_ = h->timer(300, [this] { timer_ = 0, check(); });
        else check();
    }
    void sync() { resized(), invalidate(); }
    void stopTimer() {
        if (timer_ && timerHost_) timerHost_->cancelTimer(timer_);
        timer_ = 0;
    }
    CtClassicTextView text_;
    stardraft::kit::Button revert_, compile_;
    fs::path folder_;
    std::wstring base_;       // the script as the mod has it
    std::string key_, told_;  // of the script that the text began with, and of the one that the user was told of
    int id_ = -1, edits_ = -1, line_ = -1;
    bool changed_ = false, quiet_ = false, busy_ = false, grab_ = false;
    int timer_ = 0;
    draw::Host* timerHost_ = nullptr;
};
SdlScriptTextPane gSdlScriptText;
bool sdlScriptTextChanged() { return gSdlScriptText.changed(); }
bool sdlScriptTextShown() { return gSdlScriptText.visible(); }
std::string sdlScriptTextState() { return gSdlScriptText.state(); }
void sdlScriptTextLeave() { gSdlScriptText.leave(); }
void sdlScriptTextRefresh(int id, int line) { gSdlScriptText.refresh(id, line); }
