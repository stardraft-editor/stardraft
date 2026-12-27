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
    size_t wheelStep = 0;  // the undo step that the wheel made last (0: none), and when
    std::chrono::steady_clock::time_point wheelTime;
    int wheelOn = -1, wheelOf = -1;  // the control that a step is on now, and the one of that undo step
    std::set<std::string> on;  // the plugins that the mod has
    std::vector<std::string> other;  // the other lines of its list
    std::vector<stardraft::GameMod::Map> maps;
    bool mapsRead = false;
    std::chrono::steady_clock::time_point mapsTime;
};
inline ModPageState gModPage;
void modMapsChanged() { gModPage.mapsRead = false; }
void modStartWithMap(const std::filesystem::path& map);  // (sdl_project.inc)
void modFilesShow(const std::string& name);  // (sdl_mod_files.inc: a file of the mod in the Files workspace)

// Reads what the page shows; the settings again when the file changed.
inline void modPageRefresh(bool again = false) {
    const stardraft::GameMod* mod = activeGameMod();
    if (mod != gModPage.mod) gModPage = {}, gModPage.mod = mod, again = true;
    if (!mod) return;
    // (the maps on the disk can change: read again, but not at each paint)
    if (const auto now = std::chrono::steady_clock::now(); !std::exchange(gModPage.mapsRead, true) || now - gModPage.mapsTime > std::chrono::seconds(2))
        gModPage.maps = mod->maps(), gModPage.mapsTime = std::chrono::steady_clock::now();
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
    if (!mp::writeText(mp::settingsFile(*gModPage.mod), ini, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not save the settings")), false;
    std::error_code ec;
    gModPage.ini = ini, gModPage.problems = mp::checkSettings(ini);
    gModPage.time = std::filesystem::last_write_time(mp::settingsFile(*gModPage.mod), ec);
    return true;
}
// `wheel`: a step of the wheel; the ones that follow it at once, of the same setting, are the same undo step.
inline void modPageEdit(const std::wstring& name, const std::string& ini, bool wheel = false) {
    if (!gModPage.mod || ini == gModPage.ini || !modPageWrite(ini)) return;
    const auto now = std::chrono::steady_clock::now();
    const bool more = wheel && gModPage.wheelStep == gModPage.at && gModPage.at > 0 && gModPage.at + 1 == gModPage.steps.size() && gModPage.wheelOn == gModPage.wheelOf && gModPage.steps[gModPage.at].second == name && now - gModPage.wheelTime < std::chrono::seconds(1);
    if (more) gModPage.steps[gModPage.at].first = ini;
    else {
        gModPage.steps.resize(gModPage.at + 1);
        gModPage.steps.push_back({ini, name});
        ++gModPage.at;
    }
    gModPage.wheelStep = wheel ? gModPage.at : 0, gModPage.wheelOf = gModPage.wheelOn, gModPage.wheelTime = now;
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
    if (!ok) shellErrorBox(trMessage(err), on ? shellTr(L"Could not add the plugin") : shellTr(L"Could not remove the plugin"));
    modPageRefresh(true);
    aiModPluginsChanged();
    if (id == "aice") dataModPluginsChanged();
    return ok;
}

// --- The colors of a light -------------------------------------------------------------------------------------------
// mtl's colors are factors: 1 is no change, 0 none of that color, above 1 brighter.
constexpr float kTintMax = 2;
inline float tintStep(float v) { return std::round(v * 20) / 20; }  // (a slider's steps)
inline std::wstring tintNumber(float v, int decimals = 2) {
    wchar_t b[32];
    std::swprintf(b, 32, L"%.*f", decimals, double(v));
    return b;
}
inline std::string tintPart(float v) {  // (as few digits as it needs: 0.5, 1.0, 0.333)
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", double(v));
    std::string s = b;
    while (s.back() == '0' && s[s.size() - 2] != '.') s.pop_back();
    return s;
}
inline std::string tintText(const std::array<float, 3>& rgb) { return "(" + tintPart(rgb[0]) + ", " + tintPart(rgb[1]) + ", " + tintPart(rgb[2]) + ")"; }
inline std::array<float, 3> tintOf(const std::string& text) {
    std::array<float, 3> v{1, 1, 1};
    const char* p = text.c_str();
    for (size_t k = 0; k < 3; ++k) {
        while (*p && !std::isdigit(static_cast<unsigned char>(*p)) && *p != '.' && *p != '-') ++p;
        char* end = nullptr;
        const float x = std::strtof(p, &end);
        if (end == p) break;
        v[k] = x, p = end;
    }
    return v;
}
// The color's text with the parts of `rgb` that are other ones; the rest of the text stays.
inline std::string tintInto(std::string text, const std::array<float, 3>& rgb) {
    const std::array<float, 3> was = tintOf(text);
    for (size_t k = 0; k < 3; ++k)
        if (rgb[k] != was[k]) text = mp::withTuplePart(text, k, tintPart(rgb[k]));
    return text;
}
// The text of a color of the settings: the file's, else what the game has.
inline std::string tintNow(const mp::Setting& s, const std::string& ini) {
    const auto now = mp::value(ini, s.section, s.key);
    return now && mp::valueProblem(s, *now).empty() ? *now : s.hint;
}
// The color as it is on a light gray.
inline void tintSwatch(draw::Canvas& c, draw::Rect r, const std::array<float, 3>& rgb) {
    const auto b = [](float v) { return uint8_t(std::clamp(v * 160.0f, 0.0f, 255.0f)); };
    c.roundBox(r, draw::rgb(b(rgb[0]), b(rgb[1]), b(rgb[2])), kBorderStrong, float(scale(3)));
}
inline std::string lightingInto(std::string ini, const mp::Lighting& l) {
    const mp::Lighting was = mp::lighting(ini).value_or(mp::Lighting{});
    const std::array<float, 3> white{1, 1, 1};
    // (a value that does not change keeps its text, and so do its parts; white and no cycle are the defaults)
    const auto into = [&](const char* key, const std::array<float, 3>& before, const std::array<float, 3>& now) {
        const std::string text = mp::value(ini, "lighting", key).value_or("");
        ini = mp::withValue(ini, "lighting", key, now == white ? std::nullopt : std::optional<std::string>(!text.empty() && tintOf(text) == before ? tintInto(text, now) : tintText(now)));
    };
    if (l.start != was.start) into("start", was.start, l.start);
    if (l.end != was.end) into("end", was.end, l.end);
    if (l.cycle != was.cycle) ini = mp::withValue(ini, "lighting", "cycle", l.cycle ? std::optional<std::string>(std::to_string(l.cycle)) : std::nullopt);
    return ini;
}
// Changes the settings file of the mod in `folder` (a map's tab: the Mod lighting card), and its open maps have the light at once.
// The mod must have the plugin mtl. `was`, `now`: the file's text before and after. `own`: a mission's mtl_map.ini, in place of the mod's file.
inline bool modLightWrite(const std::filesystem::path& folder, const std::function<std::string(const std::string&)>& change, std::string& was, std::string& now, std::string& err, const std::filesystem::path& own = {}) {
    stardraft::GameMod mod;
    if (!mod.open(folder, err)) return false;
    std::vector<std::pair<ModMapData*, bool>> maps;  // (a map with data of its own has its own; true: no other change of the mod waits to be read)
    const std::string stamp = modFilesStamp(folder);
    for (const auto& m : gModMapData)
        if (samePath(m->folder, folder)) maps.push_back({m.get(), m->stamp == stamp});
    if (!mp::has(mod, "mtl")) return err = "The mod needs the mtl plugin", false;
    was.clear();
    const std::filesystem::path file = own.empty() ? mp::settingsFile(mod) : own;
    mp::readText(file, was);
    if (!mp::checkSettings(was).empty()) return err = own.empty() ? "samase/mtl.ini has a problem. Correct it on the Mod page first." : "samase/mtl_map.ini of the map has a problem.", false;
    now = change(was);
    if (now != was && !mp::writeText(file, now, err)) return false;
    // The mod's own page: a step of it, when it shows this file.
    if (own.empty() && gModPage.mod && samePath(gModPage.mod->folder(), folder) && gModPage.ini == was && now != was) {
        gModPage.steps.resize(gModPage.at + 1);
        gModPage.steps.push_back({now, tr(L"Lighting")}), ++gModPage.at;
        gModPage.ini = now;
    }
    const std::string after = modFilesStamp(folder);
    for (const auto& [m, same] : maps) {
        mdat::readLighting(*m->data);
        if (same) m->stamp = m->seen = after;
    }
    return true;
}

#include "views_mod_settings.inc"

class ModPageView final : public draw::View {
public:
    bool focusable() const override { return true; }

    void paint(draw::Canvas& c) override {
        modPageRefresh();
        hits_.clear(), slides_.clear();
        painted_ = gModPage.ini;
        part_.begin(*this, c, mouse_, hits_);
        c.fill({0, 0, width(), height()}, kBg);
        const stardraft::GameMod* mod = gModPage.mod;
        if (!mod) return;
        if (std::exchange(shown_, mod->folder()) != mod->folder()) part_.forget(), scroll_ = 0;  // (another mod's tab)
        const int x0 = scale(24), w = std::min(width() - 2 * x0, scale(760));
        int y = scale(16) - scroll_;
        heading(c, x0, y, w, widen(mod->name()), 20);
        c.text({x0, y, x0 + w, y + scale(22)}, mod->folder().wstring(), kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        y += scale(36);
        const ModSettingsPart::Tab tab = part_.tabs(x0, y, gModPage.on.count("mtl") > 0);
        if (std::exchange(part_.turned, false)) scroll_ = 0;
        if (tab == ModSettingsPart::Maps) {
            for (const stardraft::GameMod::Map& m : gModPage.maps) {
                const draw::Rect r{x0, y, x0 + w, y + scale(30)};
                mapRow(c, r, m);
                y = r.bottom;
            }
            y += scale(gModPage.maps.empty() ? 0 : 8);
            int bx = button(c, x0, y, tr(L"New map"), [] { command(ID_GAMEMOD_NEWMAP); });
            bx = button(c, bx, y, tr(L"Add map\x2026"), [] { command(ID_GAMEMOD_OPENMAP); });
            if (gModPage.on.count("mtl")) button(c, bx, y, tr(L"Add .dat files to map\x2026"), [] { modPutDatInMap(); });
            y += scale(38);
        }
        if (tab == ModSettingsPart::Plugins) {
            for (const mp::Plugin& p : mp::known()) {
                const bool on = gModPage.on.count(p.id) > 0;
                const draw::Rect r{x0, y, x0 + w, y + scale(30)}, check{r.left, r.top, std::min(r.right, r.left + scale(40) + c.measure(tr(widen(p.title)))), r.bottom};
                c.fill({r.left, r.bottom - 1, r.right, r.bottom}, kBorder);
                kitpaint::drawCheck(c, check, tr(widen(p.title)), on, check.contains(mouse_));
                hits_.push_back({check, [this, id = std::string(p.id), on] { modSetPlugin(id, !on), invalidate(); }, widen(p.source)});
                y = r.bottom;
            }
            if (gModPage.on.count("aice")) {
                y += scale(10);
                button(c, x0, y, tr(L"Open iscript.txt"), [] {
                    const auto file = mp::iscriptFile(*activeGameMod()).lexically_relative(activeGameMod()->folder());
                    std::string name = narrow(file.wstring());
                    std::replace(name.begin(), name.end(), '/', '\\');
                    modFilesShow(name);
                });
                y += scale(30);
            }
        }
        if (tab >= ModSettingsPart::General) {
            for (const mp::Problem& p : gModPage.problems) {
                const draw::Rect line{x0, y, x0 + w, y + scale(24)};
                if (line.contains(mouse_)) c.fill(line, kRowHot);
                hits_.push_back({line, [this, at = p.line - 1] {
                    if (!part_.show(at)) return editText();
                    showLine_ = true, invalidate();
                }, tr(L"Go to setting")});
                c.icon({x0, y, x0 + scale(18), y + scale(22)}, int(UiIcon::Error), kTrigRed, scale(16));
                c.text({x0 + scale(24), y, x0 + w, y + scale(22)}, tr(L"Line ") + std::to_wstring(p.line) + L": " + widen(p.text), kTrigRed, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                y += scale(24);
            }
            y += scale(gModPage.problems.empty() ? 0 : 10);
            if (tab == ModSettingsPart::Upgrades) y = part_.upgrades(x0, y, w);
            if (tab == ModSettingsPart::Auras) y = part_.auras(x0, y, w);
            if (tab == ModSettingsPart::Tooltips) y = part_.tooltips(x0, y, w);
            const char* group = tab == ModSettingsPart::General ? "" : nullptr;
            for (size_t k = 0; group && k < mp::settings().size(); ++k) {
                const mp::Setting& s = mp::settings()[k];
                if (std::string_view(group) != s.group) {
                    y = part_.perUnit(x0, y, w, group);
                    y += scale(8);
                    c.text({x0, y, x0 + w, y + scale(24)}, tr(widen(s.group)), kDim, draw::kLeft | draw::kMiddle);
                    y += scale(24);
                    group = s.group;
                }
                if (s.type != mp::SettingType::Color) {
                    y = part_.setting(x0, y, w, s);
                    continue;
                }
                part_.seen(part_.lineOf(s), y);
                const auto now = mp::value(gModPage.ini, s.section, s.key);
                const draw::Rect r{x0, y, x0 + w, y + scale(30)};
                part_.name(r, s.key, tr(widen(s.name)));
                std::wstring text = now ? widen(*now) : tr(L"Default");
                if (s.type == mp::SettingType::Color) {
                    std::array<float, 3> rgb = tintOf(tintNow(s, gModPage.ini));
                    if (drag_ == int(k)) rgb = dragRgb_, text = widen(tintInto(tintNow(s, gModPage.ini), rgb));
                    const int right = r.right - scale(6) - scale(150), left = ModSettingsPart::controlLeft(r.left);
                    tintSwatch(c, {right - scale(34), r.top + scale(6), right - scale(8), r.bottom - scale(6)}, rgb);
                    const int each = (right - scale(42) - left) / 3;
                    if (each >= scale(70))
                        for (int part = 0; part < 3; ++part) {
                            const draw::Rect cell{left + part * each, r.top, left + (part + 1) * each - scale(8), r.bottom};
                            static const wchar_t* const letters[3] = {L"R", L"G", L"B"};
                            c.text({cell.left, cell.top, cell.left + scale(16), cell.bottom}, letters[part], kDim, draw::kLeft | draw::kMiddle);
                            const Slide slide{{cell.left + scale(20), cell.top, cell.right - scale(8), cell.bottom}, int(k), part, rgb};
                            const bool over = drag_ == int(k) ? dragPart_ == part : drag_ < 0 && cell.contains(mouse_);
                            kitpaint::drawSliderFace(c, slide.r.left, slide.r.right, (cell.top + cell.bottom) / 2, rgb[size_t(part)] / kTintMax, over);
                            slides_.push_back(slide);
                        }
                }
                const int vw = std::min(c.measure(text) + scale(14), scale(360));
                value(c, {r.right - scale(6) - vw, r.top + scale(3), r.right - scale(6), r.bottom - scale(3)}, text, !now, now && !mp::valueProblem(s, *now).empty(),
                      [this, k](draw::Rect at) { edit(k, at); }, widen(std::string("[") + s.section + "] " + s.key));
                part_.rowMenu(r, s.section, s.key, now, tr(widen(s.name)), now ? std::function<void(const std::string&)>([this, k](const std::string& was) { write(k, was, std::nullopt); }) : nullptr,
                              [this, k](const std::string& was, const std::string& v) { write(k, was, v); }, tr(L"Use default"));
                y = r.bottom;
            }
            y += scale(12);
            button(c, x0, y, tr(L"Edit as text"), [this] { editText(); });
            y += scale(28);
        }
        contentH_ = y + scroll_ + scale(24);
        if (std::exchange(showLine_, false) && part_.lineY >= 0) scroll_ += part_.lineY - height() / 3, invalidate();  // (the problem's setting)
        scroll_ = std::clamp(scroll_, 0, std::max(0, contentH_ - height()));
        if (focusAt_ >= 0 && hasFocus()) {
            std::vector<size_t> stops = focusStops();
            if (stops.empty()) return;
            focusAt_ = std::min(focusAt_, int(stops.size()) - 1);
            paintFocusOutline(c, hits_[stops[size_t(focusAt_)]].r);
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (drag_ >= 0 && (dragMod_ != gModPage.mod || dragMod_ != activeGameMod())) {  // (another tab came with the slider held)
            drag_ = -1;
            if (draw::Host* h = host()) h->capture(*this, false);
            return invalidate(), true;
        }
        if (drag_ >= 0) {  // (a color's slider: the value is written when the mouse button goes up)
            dragRgb_[size_t(dragPart_)] = tintStep(std::clamp(float(e.pt.x - dragTrack_.left) / float(std::max(1, dragTrack_.width())), 0.0f, 1.0f) * kTintMax);
            if (e.kind == draw::MouseKind::Up) {
                const mp::Setting& s = mp::settings()[size_t(std::exchange(drag_, -1))];
                if (draw::Host* h = host()) h->capture(*this, false);
                if (dragRgb_ != dragFrom_) modPageEdit(tr(widen(s.name)), mp::withValue(gModPage.ini, s.section, s.key, tintInto(tintNow(s, gModPage.ini), dragRgb_)));
            }
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Wheel) {
            if (painted_ != gModPage.ini) return invalidate(), true;  // (the click areas are of the text before)
            stepsOn(e.pt);
            if (const Slide* s = slideAt(e.pt); s && draw::wheelStep(e)) return stepSlide(*s, e.wheel > 0 ? 1 : -1), true;
            if (const Hit* h = stepAt(e.pt); h && draw::wheelStep(e)) {  // (a part of a notch waits)
                wheelAcc_ += e.wheel;
                const int n = int(wheelAcc_);
                wheelAcc_ -= float(n);
                if (n) {
                    const auto step = h->step;
                    step(n);
                }
                return invalidate(), true;
            }
            wheelAcc_ = 0;
            scroll_ = std::clamp(scroll_ - int(e.wheel * float(scale(60))), 0, std::max(0, contentH_ - height()));
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (!hasFocus()) focus();
            focusAt_ = -1;
            if (painted_ != gModPage.ini) return invalidate(), true;  // (the click areas are of the text before)
            for (const Slide& s : slides_)
                if (draw::Rect{s.r.left - scale(8), s.r.top, s.r.right + scale(8), s.r.bottom}.contains(e.pt)) {
                    dragMod_ = gModPage.mod, drag_ = s.setting, dragPart_ = s.part, dragRgb_ = dragFrom_ = s.rgb, dragTrack_ = s.r;
                    dragRgb_[size_t(s.part)] = tintStep(std::clamp(float(e.pt.x - s.r.left) / float(std::max(1, s.r.width())), 0.0f, 1.0f) * kTintMax);
                    if (draw::Host* h = host()) h->capture(*this, true);
                    return invalidate(), true;
                }
            stepsOn(e.pt);
            for (const Hit& h : hits_)
                if (h.click && h.r.contains(e.pt)) {
                    auto f = h.click;
                    return f(), true;
                }
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) {
            if (!hasFocus()) focus();
            if (painted_ != gModPage.ini) return invalidate(), true;
            for (const Hit& h : hits_)
                if (h.menu && h.r.contains(e.pt)) {
                    auto f = h.menu;
                    return f(e.pt), true;
                }
            return true;
        }
        return false;
    }
    draw::Rect wheelTarget(draw::Point pt) override {  // (a value: draw::WheelGesture)
        if (const Slide* s = slideAt(pt)) return s->r;
        const Hit* h = stepAt(pt);
        return h ? h->r : draw::Rect{};
    }
    int wheelScrolls(draw::Point) override { return contentH_ > height(); }
    // The keys: Tab goes through the controls, Enter or Space selects, Up and Down step a value (else they scroll), the menu
    // key or Shift+F10 opens the menu.
    bool tabWithin(bool back) override {
        const int n = int(focusStops().size()), next = focusAt_ < 0 ? (back ? n - 1 : 0) : focusAt_ + (back ? -1 : 1);
        if (next < 0 || next >= n) return focusAt_ = -1, invalidate(), false;
        focusAt_ = next;
        const draw::Rect& r = hits_[focusStops()[size_t(next)]].r;
        if (r.top < 0) scroll_ += r.top - scale(8);
        if (r.bottom > height()) scroll_ += r.bottom - height() + scale(8);
        return invalidate(), true;
    }
    void tabbedTo(bool back) override { focusAt_ = -1, tabWithin(back); }
    void focusChanged(bool has) override {
        if (!has) invalidate();
    }
    bool key(const draw::KeyEvent& e) override {
        using draw::Key;
        if (!e.down || (e.mods & (draw::kCtrl | draw::kAlt | draw::kSuper))) return false;
        const auto stops = focusStops();
        if (focusAt_ >= 0 && focusAt_ < int(stops.size())) {
            if (painted_ != gModPage.ini) return invalidate(), true;
            const Hit h = hits_[stops[size_t(focusAt_)]];
            if (e.key == Key::Enter || e.key == Key::Space) return h.click(), true;
            stepsOn({(h.r.left + h.r.right) / 2, (h.r.top + h.r.bottom) / 2});
            if (h.step && (e.key == Key::Up || e.key == Key::Down)) return h.step(e.key == Key::Up ? 1 : -1), true;
            if (e.key == Key::F10 && (e.mods & draw::kShift)) {
                for (const Hit& m : hits_)
                    if (m.menu && m.r.contains({h.r.left + 1, (h.r.top + h.r.bottom) / 2})) {
                        const auto f = m.menu;
                        return f({h.r.left, h.r.bottom}), true;
                    }
                return true;
            }
        }
        const int most = std::max(0, contentH_ - height());
        int to = scroll_;
        switch (e.key) {
        case Key::PageUp: to -= height() * 3 / 4; break;
        case Key::PageDown: to += height() * 3 / 4; break;
        case Key::Up: to -= scale(32); break;
        case Key::Down: to += scale(32); break;
        case Key::Home: to = 0; break;
        case Key::End: to = most; break;
        default: return false;
        }
        scroll_ = std::clamp(to, 0, most);
        return invalidate(), true;
    }
    void captureLost() override {  // (another window came to the front with a slider held: its value is not kept)
        if (std::exchange(drag_, -1) >= 0) invalidate();
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (drag_ >= 0) return draw::Cursor::Hand;
        for (const Slide& s : slides_)
            if (s.r.contains(pt)) return draw::Cursor::Hand;
        for (const Hit& h : hits_)
            if (h.click && h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.click && h.r.contains(pt)) return h.tip;
        return {};
    }
    std::string state() const {
        std::string s = "mod plugins=";
        for (const std::string& p : gModPage.on) s += p + ",";
        return s + " problems=" + std::to_string(gModPage.problems.size()) + " steps=" + std::to_string(gModPage.at) + part_.state();
    }

private:
    using Hit = ModSettingsPart::Hit;
    ModSettingsPart part_;
    std::filesystem::path shown_;  // the mod of the last paint
    // The settings changed in another program while a box was open: nothing is written.
    static bool changedSince(const std::string& was) {
        modPageRefresh();
        if (gModPage.ini == was) return false;
        return setMessage(tr(L"Another program changed the settings. Try again.")), true;
    }
    struct Slide {  // one of the three sliders of a color
        draw::Rect r;
        int setting, part;
        std::array<float, 3> rgb;
    };
    std::vector<Hit> hits_;
    std::vector<Slide> slides_;
    int drag_ = -1, dragPart_ = 0;  // the setting whose slider is dragged (-1: none)
    const stardraft::GameMod* dragMod_ = nullptr;
    std::array<float, 3> dragRgb_{}, dragFrom_{};
    draw::Rect dragTrack_{};
    draw::Point mouse_{-1, -1};
    int scroll_ = 0, contentH_ = 0;
    std::string painted_;  // the text that the click areas are of
    int focusAt_ = -1;  // the control with the keyboard (of focusStops; -1: none)
    float wheelAcc_ = 0;
    bool showLine_ = false;  // the next paint scrolls to the setting of a problem

    std::vector<size_t> focusStops() const {
        std::vector<size_t> out;
        for (size_t k = 0; k < hits_.size(); ++k)
            if (hits_[k].click && !hits_[k].hover) out.push_back(k);
        return out;
    }
    // The steps that come now are of the control at `pt`: only steps of one control are one undo step.
    void stepsOn(draw::Point pt) {
        gModPage.wheelOn = -1;
        for (size_t k = 0; k < slides_.size(); ++k)
            if (slides_[k].r.contains(pt)) gModPage.wheelOn = 1000000 + int(k);
        int n = 0;
        for (const Hit& h : hits_) {
            if (!h.step) continue;
            if (h.r.contains(pt)) return void(gModPage.wheelOn = n);
            ++n;
        }
    }
    const Hit* stepAt(draw::Point pt) const {
        for (const Hit& h : hits_)
            if (h.step && h.r.contains(pt)) return &h;
        return nullptr;
    }
    const Slide* slideAt(draw::Point pt) const {
        for (const Slide& s : slides_)
            if (s.r.contains(pt)) return &s;
        return nullptr;
    }
    // A color's value that is read as the text `was` was: nothing when another program changed the file.
    void write(size_t k, const std::string& was, const std::optional<std::string>& v, bool wheel = false) {
        const mp::Setting& s = mp::settings()[k];
        if (changedSince(was)) return;
        modPageEdit(tr(widen(s.name)), mp::withValue(gModPage.ini, s.section, s.key, v), wheel);
        invalidate();
    }
    void stepSlide(const Slide& s, int by) {
        auto rgb = s.rgb;
        float& v = rgb[size_t(s.part)];
        v = std::clamp(tintStep(v + float(by) * 0.05f), std::min(0.0f, v), std::max(kTintMax, v));  // (a value past the slider's end does not jump to it)
        if (rgb != s.rgb) write(size_t(s.setting), std::string(gModPage.ini), tintInto(tintNow(mp::settings()[size_t(s.setting)], gModPage.ini), rgb), true);
    }

    void heading(draw::Canvas& c, int x, int& y, int w, const std::wstring& text, int px) {
        draw::FontDesc fd;
        fd.bold = true, fd.px = px ? scale(px) : 0;
        const draw::Font of = c.setFont(c.font(fd));
        c.text({x, y, x + w, y + scale(30)}, text, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        y += scale(32);
    }
    // A map of the mod: a click opens it with the mod. Under the mouse: start the game with it, and off the list.
    void mapRow(draw::Canvas& c, draw::Rect r, const stardraft::GameMod::Map& m) {
        const bool over = r.contains(mouse_), open = findOpenMap(m.path) >= 0;
        kitpaint::drawListRow(c, r, false, over);
        c.fill({r.left, r.bottom - 1, r.right, r.bottom}, kBorder);
        c.icon({r.left + scale(4), r.top, r.left + scale(24), r.bottom}, int(UiIcon::Map), open ? kAccent : kDim, scale(16));
        const std::wstring name = m.path.filename().wstring();
        const draw::Rect icons{r.right - scale(60), r.top, r.right, r.bottom};
        const int nameRight = std::min(r.left + scale(32) + c.measure(name), icons.left);
        c.text({r.left + scale(32), r.top, nameRight, r.bottom}, name, m.there ? kText : kFaint, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        const std::wstring where = !m.there ? tr(L"Not found") : m.inFolder ? m.path.parent_path().lexically_relative(gModPage.mod->folder()).wstring() : m.path.parent_path().wstring();
        if (nameRight + scale(60) < icons.left && where != L".")
            c.text({nameRight + scale(16), r.top, icons.left - scale(8), r.bottom}, where, m.there ? kDim : kTrigRed, draw::kRight | draw::kMiddle | draw::kEllipsis);
        const auto icon = [&](int at, UiIcon g, kitpaint::Tone tone, std::function<void()> click, const std::wstring& tip) {
            const draw::Rect b = kitpaint::square({r.right - scale(at), r.top + scale(2), r.right - scale(at - 26), r.bottom - scale(2)});
            kitpaint::drawIconFace(c, b, g, tone, false, b.contains(mouse_));
            hits_.push_back({b, std::move(click), tip});
            hits_.back().hover = true;
        };
        const auto off = [this, path = m.path] {
            std::string err;
            if (!gModPage.mod->removeMap(path, err)) shellErrorBox(trMessage(err), tr(L"Could not change the list"));
            else if (const auto with = modMapKnown(path); with && samePath(*with, gModPage.mod->folder())) modMapRemember(path, {});  // (it opens without the mod now)
            modMapsChanged(), invalidate();
        };
        if (over && !m.inFolder) icon(28, UiIcon::Close, kitpaint::Tone::Danger, off, tr(L"Remove from list"));
        if (over && m.there) icon(m.inFolder ? 28 : 56, UiIcon::Play, kitpaint::Tone::Normal, [path = m.path] { modStartWithMap(path); }, tr(L"Start the game with this map"));
        const auto go = [path = m.path, folder = gModPage.mod->folder()] { openMapWithMod(path, folder); };
        if (m.there) hits_.push_back({r, go, open ? tr(L"Go to open map") : tr(L"Open map")});
        else hits_.push_back({r, nullptr, L""});
        hits_.back().menu = [this, go, name, path = m.path, there = m.there, inFolder = m.inFolder, off](draw::Point at) {
            using P = ModSettingsPart;
            std::vector<stardraft::kit::MenuItem> items{P::menuItem(tr(L"Open map"), UiIcon::Open, go, there), P::menuItem(tr(L"Start the game with this map"), UiIcon::Play, [path] { modStartWithMap(path); }, there),
                                                        P::menuItem(tr(L"Show in folder"), UiIcon::Folder, [path] { shellRevealFile(path); }, there)};
            if (!inFolder) items.push_back(P::menuLine()), items.push_back(P::menuItem(tr(L"Remove from list"), UiIcon::Remove, off));
            shellPopupMenuAt(*this, at, std::move(items), name, {});
        };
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
        const std::string was = gModPage.ini;
        std::string v;
        ValuePopSpec spec;
        spec.type = "Text", spec.title = tr(widen(s.name)), spec.initial = now ? *now : s.hint;
        spec.problem = [&s](const std::string& t) {
            const std::string one = modset::trimmed(t);
            return one.empty() ? std::wstring() : widen(mp::valueProblem(s, one));
        };
        if (!shellEditValue(*this, at, spec, v)) return;
        v = modset::trimmed(v);
        if (v != (now ? *now : s.hint)) write(k, was, v.empty() ? std::nullopt : std::optional<std::string>(v));
    }
    void editText() {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = L"mtl.ini", spec.code = true, spec.initial = gModPage.ini;
        spec.initial.erase(std::remove(spec.initial.begin(), spec.initial.end(), '\r'), spec.initial.end());
        const std::string shown = spec.initial, was = gModPage.ini;
        std::string text, out;
        if (!shellEditValue(*this, {scale(24), scale(120), scale(760), scale(150)}, spec, text)) return;
        if (text == shown || changedSince(was)) return;
        const bool lf = gModPage.ini.find('\n') != std::string::npos && gModPage.ini.find('\r') == std::string::npos;  // (the file's own line ends)
        for (char ch : text) out += ch == '\n' && !lf ? "\r\n" : std::string(1, ch);
        modPageEdit(tr(L"Edit settings as text"), out);
        invalidate();
    }
};
