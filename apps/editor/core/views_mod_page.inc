// The Mod page of a game mod's tab (File > Mod; portable view, the SDL program shows it: sdl_project.inc): the plugins
// of Samase in the mod, each on or off, and what they add: mtl's settings (samase\mtl.ini) as values, the file as text
// for the settings with more than one value, the .dat files for a map, and aice's iscript.txt.
// The model is stardraft::mod_plugins (include/stardraft/mod_plugins.h). The settings' changes have Undo and Redo.

#include "stardraft/mod_plugins.h"

namespace mp = stardraft::mod_plugins;

// The program's: a plugin's file and the licences (built into the program); empty: this system has none.
stardraft::Bytes modPluginFile(const std::string& name);
void modPutDatInMap();     // (sdl_project.inc: asks for a map and puts the mod's .dat files in it)
void aiModPluginsChanged();  // (the AI scripts read the mod's plugins again)
std::vector<std::string> aiModProblems();  // (sdl_ai_scripts.inc)

struct ModPageState {
    const stardraft::GameMod* mod = nullptr;
    std::string ini;
    std::filesystem::file_time_type time{};  // (the file's: another program can save it)
    std::vector<mp::Problem> problems;
    std::vector<std::pair<std::string, std::wstring>> steps;  // the file's text after each step, and the step's name
    size_t at = 0;
    std::set<std::string> on;  // the plugins that the mod has
    std::vector<std::string> other;  // the other lines of its list
};
inline ModPageState gModPage;

// Reads what the page shows; the settings again when the file changed.
inline void modPageRefresh(bool again = false) {
    const stardraft::GameMod* mod = activeGameMod();
    if (mod != gModPage.mod) gModPage = {}, gModPage.mod = mod, again = true;
    if (!mod) return;
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(mp::settingsFile(*mod), ec);
    if (!again && time == gModPage.time) return;
    gModPage.time = time;
    gModPage.on.clear();
    for (const mp::Plugin& p : mp::known())
        if (mp::has(*mod, p.id)) gModPage.on.insert(p.id);
    std::string ini;
    mp::readText(mp::settingsFile(*mod), ini);
    if (gModPage.steps.empty() || ini != gModPage.ini) gModPage.steps = {{ini, L""}}, gModPage.at = 0;
    gModPage.ini = ini;
    gModPage.problems = mp::checkSettings(ini);
}
inline void modPageForget(const stardraft::GameMod* mod) {
    if (mod && gModPage.mod == mod) gModPage = {};
}
inline bool modPageWrite(const std::string& ini) {
    std::string err;
    if (!mp::writeText(mp::settingsFile(*gModPage.mod), ini, err)) return shellErrorBox(widen(err), shellTr(L"Could not save the settings")), false;
    std::error_code ec;
    gModPage.ini = ini, gModPage.problems = mp::checkSettings(ini);
    gModPage.time = std::filesystem::last_write_time(mp::settingsFile(*gModPage.mod), ec);
    return true;
}
inline void modPageEdit(const std::wstring& name, const std::string& ini) {
    if (!gModPage.mod || ini == gModPage.ini || !modPageWrite(ini)) return;
    gModPage.steps.resize(gModPage.at + 1);
    gModPage.steps.push_back({ini, name});
    ++gModPage.at;
}
bool modPageShows() { return gWorkspace == Workspace::Project && activeGameMod(); }
bool modPageCanUndo(bool redo) { return redo ? gModPage.at + 1 < gModPage.steps.size() : gModPage.at > 0; }
std::wstring modPageStepName(bool redo) { return modPageCanUndo(redo) ? gModPage.steps[gModPage.at + (redo ? 1 : 0)].second : std::wstring(); }
bool modPageUndo(bool redo, size_t count) {
    modPageRefresh();
    size_t at = gModPage.at;
    while (count-- && (redo ? at + 1 < gModPage.steps.size() : at > 0)) at += redo ? 1 : size_t(-1);
    if (at == gModPage.at || !modPageWrite(gModPage.steps[at].first)) return false;
    gModPage.at = at;
    return true;
}
UndoHistory modPageHistory() {
    UndoHistory h;
    for (size_t i = gModPage.at; i > 0 && h.done.size() < kHistoryShown; --i) h.done.push_back(gModPage.steps[i].second);
    for (size_t i = gModPage.at + 1; i < gModPage.steps.size() && h.redo.size() < kHistoryShown; ++i) h.redo.push_back(gModPage.steps[i].second);
    return h;
}

// Turns a plugin of the mod on or off.
bool modSetPlugin(const std::string& id, bool on) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return false;
    std::string err;
    stardraft::Bytes iscript;
    if (on && id == "aice") {  // (the mod's own scripts, else the game's)
        std::string own;
        if (mp::readText(mp::scriptFile(*mod, "iscript.bin"), own)) iscript.assign(own.begin(), own.end());
        else shellState().data.readFile("scripts\\iscript.bin", iscript, err);
    }
    err.clear();
    const bool ok = on ? mp::add(*mod, id, modPluginFile(id + ".dll"), modPluginFile("licence.txt"), iscript, err) : mp::remove(*mod, id, err);
    if (!ok) shellErrorBox(widen(err), on ? shellTr(L"Could not add the plugin") : shellTr(L"Could not remove the plugin"));
    modPageRefresh(true);
    aiModPluginsChanged();
    return ok;
}

class ModPageView final : public draw::View {
public:
    bool focusable() const override { return true; }

    void paint(draw::Canvas& c) override {
        modPageRefresh();
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        const stardraft::GameMod* mod = gModPage.mod;
        if (!mod) return;
        const int x0 = scale(24), w = std::min(width() - 2 * x0, scale(760));
        int y = scale(16) - scroll_;
        heading(c, x0, y, w, widen(mod->name()), 20);
        c.text({x0, y, x0 + w, y + scale(22)}, mod->folder().wstring(), kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        y += scale(36);
        heading(c, x0, y, w, tr(L"Plugins"), 0);
        for (const mp::Plugin& p : mp::known()) {
            const bool on = gModPage.on.count(p.id) > 0;
            const draw::Rect r{x0, y, x0 + w, y + scale(30)}, chip{r.right - scale(70), r.top + scale(3), r.right - scale(6), r.bottom - scale(3)};
            row(c, r, tr(widen(p.title)));
            value(c, chip, on ? tr(L"On") : tr(L"Off"), !on, false, [this, id = std::string(p.id), on](draw::Rect) { modSetPlugin(id, !on), invalidate(); }, widen(p.source));
            y = r.bottom;
        }
        if (gModPage.on.count("aice")) {
            y += scale(10);
            button(c, x0, y, tr(L"Open iscript.txt"), [] { shellOpenInEditor(mp::iscriptFile(*activeGameMod())); });
            y += scale(30);
        }
        if (gModPage.on.count("mtl")) {
            y += scale(18);
            heading(c, x0, y, w, tr(L"Settings"), 0);
            int bx = button(c, x0, y, tr(L"Edit as text"), [this] { editText(); });
            button(c, bx, y, tr(L"Put .dat files in a map\x2026"), [] { modPutDatInMap(); });
            y += scale(38);
            for (const mp::Problem& p : gModPage.problems) {
                c.icon({x0, y, x0 + scale(18), y + scale(22)}, int(UiIcon::Error), kTrigRed, scale(16));
                c.text({x0 + scale(24), y, x0 + w, y + scale(22)}, tr(L"Line ") + std::to_wstring(p.line) + L": " + widen(p.text), kTrigRed, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                y += scale(24);
            }
            const char* group = "";
            for (size_t k = 0; k < mp::settings().size(); ++k) {
                const mp::Setting& s = mp::settings()[k];
                if (std::string_view(group) != s.group) {
                    y += scale(8);
                    c.text({x0, y, x0 + w, y + scale(24)}, tr(widen(s.group)), kDim, draw::kLeft | draw::kMiddle);
                    y += scale(24);
                    group = s.group;
                }
                const auto now = mp::value(gModPage.ini, s.section, s.key);
                const draw::Rect r{x0, y, x0 + w, y + scale(30)};
                row(c, r, tr(widen(s.name)));
                std::wstring text = now ? widen(*now) : tr(L"Default");
                if (now && s.type == mp::SettingType::Switch) text = isOn(*now) ? tr(L"On") : tr(L"Off");
                const int vw = std::min(c.measure(text) + scale(14), scale(360));
                value(c, {r.right - scale(6) - vw, r.top + scale(3), r.right - scale(6), r.bottom - scale(3)}, text, !now, now && !mp::valueProblem(s, *now).empty(),
                      [this, k](draw::Rect at) { edit(k, at); }, widen(std::string("[") + s.section + "] " + s.key));
                y = r.bottom;
            }
        }
        contentH_ = y + scroll_ + scale(24);
        scroll_ = std::clamp(scroll_, 0, std::max(0, contentH_ - height()));
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) {
            scroll_ = std::clamp(scroll_ - int(e.wheel * float(scale(60))), 0, std::max(0, contentH_ - height()));
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (!hasFocus()) focus();
            for (const Hit& h : hits_)
                if (h.r.contains(e.pt)) {
                    auto f = h.click;
                    return f(), true;
                }
            return true;
        }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.key != draw::Key::PageUp && e.key != draw::Key::PageDown)) return false;
        scroll_ = std::clamp(scroll_ + (e.key == draw::Key::PageUp ? -1 : 1) * height() * 3 / 4, 0, std::max(0, contentH_ - height()));
        return invalidate(), true;
    }
    draw::Cursor cursor(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return h.tip;
        return {};
    }
    std::string state() const {
        std::string s = "mod plugins=";
        for (const std::string& p : gModPage.on) s += p + ",";
        return s + " problems=" + std::to_string(gModPage.problems.size()) + " steps=" + std::to_string(gModPage.at);
    }

private:
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        std::wstring tip;
    };
    std::vector<Hit> hits_;
    draw::Point mouse_{-1, -1};
    int scroll_ = 0, contentH_ = 0;

    static bool isOn(const std::string& v) { return v == "true" || v == "True" || v == "1" || v == "y" || v == "Y"; }
    void heading(draw::Canvas& c, int x, int& y, int w, const std::wstring& text, int px) {
        draw::FontDesc fd;
        fd.bold = true, fd.px = px ? scale(px) : 0;
        const draw::Font of = c.setFont(c.font(fd));
        c.text({x, y, x + w, y + scale(30)}, text, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        y += scale(32);
    }
    void row(draw::Canvas& c, draw::Rect r, const std::wstring& name) {
        c.fill({r.left, r.bottom - 1, r.right, r.bottom}, kBorder);
        c.text({r.left, r.top, r.right - scale(80), r.bottom}, name, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
    }
    void value(draw::Canvas& c, draw::Rect r, const std::wstring& text, bool dim, bool bad, std::function<void(draw::Rect)> click, const std::wstring& tip) {
        kitpaint::drawChipFace(c, r, r.contains(mouse_), false, bad);
        c.text(r, text, bad ? kTrigRed : dim ? kDim : kTrigBlue, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        hits_.push_back({r, [click = std::move(click), r] { click(r); }, tip});
    }
    int button(draw::Canvas& c, int x, int y, const std::wstring& text, std::function<void()> click) {
        const draw::Rect r{x, y, x + c.measure(text) + scale(24), y + scale(28)};
        kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hits_.push_back({r, std::move(click), L""});
        return r.right + scale(8);
    }
    void edit(size_t k, draw::Rect at) {
        const mp::Setting& s = mp::settings()[k];
        const auto now = mp::value(gModPage.ini, s.section, s.key);
        const std::wstring step = tr(widen(s.name));
        std::string v;
        if (s.type == mp::SettingType::Switch) {
            ListPickView list(tr(widen(s.name)), {{tr(L"Default"), L"", "-"}, {tr(L"On"), L"", "true"}, {tr(L"Off"), L"", "false"}}, !now ? "-" : isOn(*now) ? "true" : "false");
            const draw::Point o = origin();
            if (!runListPick(list, {o.x + at.left, o.y + at.bottom + scale(2)})) return;
            v = list.result() == "-" ? "" : list.result();
        } else {
            ValuePopSpec spec;
            spec.type = "Text", spec.title = tr(widen(s.name)), spec.initial = now ? *now : "", spec.help = tr(L"Empty: the default. Form: ") + tr(widen(s.hint));
            if (!shellEditValue(*this, at, spec, v)) return;
            while (!v.empty() && (v.back() == ' ' || v.back() == '\n')) v.pop_back();
            while (!v.empty() && v.front() == ' ') v.erase(0, 1);
            if (const std::string bad = v.empty() ? "" : mp::valueProblem(s, v); !bad.empty()) return setMessage(widen(bad));
        }
        modPageEdit(step, mp::withValue(gModPage.ini, s.section, s.key, v.empty() ? std::nullopt : std::optional<std::string>(v)));
        invalidate();
    }
    void editText() {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = L"mtl.ini", spec.code = true, spec.initial = gModPage.ini;
        spec.initial.erase(std::remove(spec.initial.begin(), spec.initial.end(), '\r'), spec.initial.end());
        const std::string shown = spec.initial;
        std::string text, out;
        if (!shellEditValue(*this, {scale(24), scale(120), scale(760), scale(150)}, spec, text)) return;
        if (text == shown) return;
        const bool lf = gModPage.ini.find('\n') != std::string::npos && gModPage.ini.find('\r') == std::string::npos;  // (the file's own line ends)
        for (char ch : text) out += ch == '\n' && !lf ? "\r\n" : std::string(1, ch);
        modPageEdit(tr(L"Edit the settings as text"), out);
        invalidate();
    }
};
