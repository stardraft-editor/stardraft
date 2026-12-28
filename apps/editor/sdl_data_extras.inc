// The Data workspace's tables that are not .dat files, on this system (the Windows program's data_extras.inc): the
// Strings tab (the hotkey and type of a button's text, the core's game text editor and the game's preview), the Buttons
// tab (the command card, the set's buttons and the selected button's fields, with the button's tooltip) and the
// Requirements section of the Units, Upgrades, Tech Data and Orders forms (the core's paint, paintRequirementList, on the
// kit faces of core/kit_paint.inc). The model is the core's (core/data_model.inc: dataExtras(); views_data_strings.inc,
// views_data_buttons.inc, views_data_requirements.inc); a change is saved with its undo step as on Windows
// (sdlDataSaved). The sizes are the Windows form's (kitpaint::formLayout); the icons are the palette's pictures
// (sdlDataImage, sdl_data.inc); a button drags to another place on the card or row in the list. Not on this system
// yet: the tooltip's own editor (a click opens the string in the Strings tab) and the value boxes' open buttons. Included by sdl_data.inc before the form's host, which
// calls sdlPaintExtraTab and sdlPaintRequirements and gives the click areas (sdlFormArea, sdlFormHot).

void sdlFormArea(draw::Rect r, std::function<void()> click, const std::wstring& tip, bool hand);
bool sdlFormHot(draw::Rect r);
void sdlDataSaved();
void sdlDataGoTo(const std::string& dat, int e);
draw::Image sdlDataImage(DataPicture p);
extern DataFormView gSdlDataForm;

// A change to the strings, the button sets or the requirements: saved with its undo step, and the form repaints.
void sdlExtrasChanged() {
    sdlDataSaved();
    gSdlDataForm.invalidate();
}

void sdlFormStep(std::function<void(int, int)> step);  // (sdl_data.inc: the wheel over the area made last, and its right button)
void sdlFormMenu(std::function<void(draw::Point)> menu);

// The wheel over a closed pick box: its click runs, and sdlChoose gives the value `by` rows up (above 0) or down in place of
// a list. One step for one click: a second list of it gives nothing.
struct SdlChooseStep {
    bool on = false;
    int by = 0;
} gSdlChooseStep;
void sdlStepPick(const std::function<void(draw::Rect)>& click, draw::Rect r, int by) {
    gSdlChooseStep = {true, by};
    click(r);
    gSdlChooseStep = {};
}

// The list picker (core/views_list_pick.inc, as the Windows program's showListPicker: the search, the sections and each
// row's icon) under `box` of the form (or of `from`; empty: at the mouse): true with the item's value in `out`.
bool sdlChoose(const std::wstring& prompt, const std::vector<ListPickItem>& items, const std::string& current, std::string& out, draw::Rect box = {},
               const draw::View* from = nullptr, const std::wstring& search = L"") {
    if (items.empty()) return false;
    if (gSdlChooseStep.on) {
        const int by = std::exchange(gSdlChooseStep.by, 0);
        int at = -1;
        for (size_t k = 0; k < items.size() && at < 0; ++k)
            if (items[k].value == current) at = int(k);
        if (!by || at < 0) return false;  // (a value that the list does not have stays)
        const int next = std::clamp(at - by, 0, int(items.size()) - 1);
        if (next == at) return false;
        setMessage(prompt + L": " + items[size_t(next)].label);
        return out = items[size_t(next)].value, true;
    }
    ListPickView v(prompt, items, current);
    if (!search.empty()) v.setSearch(search);  // (a letter typed in the Table view's cell: the list starts with it)
    v.iconOf = [](const ListPickItem& it) { return it.iconDat.empty() || it.icon < 0 ? draw::Image{} : sdlDataImage(dataRefPicture(it.iconDat, uint32_t(it.icon))); };
    const draw::View& form = from ? *from : static_cast<const draw::View&>(gSdlDataForm);
    draw::Point at{box.left, box.bottom + scale(2)};
    if (box.empty())
        if (draw::Host* h = form.host()) at = h->mouse(form);
    const draw::Point o = form.origin();
    if (gMenuShotPick >= 0) {  // (a test's Pick<n>: item n)
        const int n = std::exchange(gMenuShotPick, -2);
        if (n >= int(items.size())) return false;
        std::printf("list: picked %s\n", narrow(items[size_t(n)].label).c_str());
        return out = items[size_t(n)].value, true;
    }
    if (gPopShot.wanted) {  // (a snapshot: the list shows in the picture, sdl_popshot.inc)
        auto shown = std::make_unique<ListPickView>(prompt, items, current);
        shown->iconOf = v.iconOf;
        const draw::Point size = shown->outerSize();
        popShotTake(std::move(shown), {o.x + at.x, o.y + at.y}, size);
        return false;
    }
    if (!runListPick(v, {o.x + at.x, o.y + at.y})) return false;
    out = v.result();
    return true;
}

// The Mod page's pictures and lists (core/views_mod_settings.inc).
draw::Image modSettingPicture(const std::string& dat, int v) {
    sdlDataLoad();
    if (v < 0 || v >= datEntries(dat)) return {};
    return sdlDataImage(dat == "units" ? DataPicture{DataPicture::Unit, v} : dataRefPicture(dat, uint32_t(v)));
}
void modSettingPlay(int sound) { sdlSfxToggle(sound); }
void modSettingDrawImage(draw::Canvas& c, int image, draw::Rect r) {
    datapics::drawGameImage(c, image, dataSprites().script(image).initFrame, false, 0, (r.left + r.right) / 2, (r.top + r.bottom) / 2, 0.4f);
}
bool modSettingPick(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, const std::string& now, std::string& out) {
    return sdlChoose(prompt, items, now, out, at, &from);
}
bool modSettingPickMore(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, std::set<std::string>& checked) {
    if (items.empty()) return false;
    if (gMenuShotPick >= 0) {  // (a test's Pick<n>: a press on item n, then OK)
        const int n = std::exchange(gMenuShotPick, -2);
        if (n >= int(items.size())) return false;
        std::printf("list: picked %s\n", narrow(items[size_t(n)].label).c_str());
        if (!checked.erase(items[size_t(n)].value)) checked.insert(items[size_t(n)].value);
        return true;
    }
    ListPickView v(prompt, items, "");
    v.setMulti(checked, shellTr(L"OK"));
    v.iconOf = [](const ListPickItem& it) { return it.iconDat.empty() ? draw::Image{} : modSettingPicture(it.iconDat, it.icon); };
    const draw::Point o = from.origin();
    if (!runListPick(v, {o.x + at.left, o.y + at.bottom + scale(2)})) return false;
    checked = v.checked();
    return true;
}

// --- The kit faces with their click areas (the Windows program's ui_kit.inc parts) -----------------------------------

namespace sdlx {

void iconButton(draw::Canvas& c, draw::Rect r, kitpaint::Ico g, std::function<void()> click, const std::wstring& tip, kitpaint::Tone tone = kitpaint::Tone::Normal,
                bool enabled = true);
// A dropdown's face (with the value's icon); a click gets its box (ui::pickBox), and so does the wheel over it (sdlStepPick:
// the click opens one list with sdlChoose). `open`: the open button after the box (go to the value's entry; openEntry).
void pickBox(draw::Canvas& c, draw::Rect r, const std::wstring& text, bool changed, std::function<void(draw::Rect)> click, const std::wstring& tip = L"",
             int number = -1, draw::Image icon = {}, std::function<void()> open = nullptr) {
    kitpaint::drawPickFace(c, r, text, changed, sdlFormHot(r), icon, number);
    sdlFormArea(r, [r, click] { click(r); }, tip, true);
    sdlFormStep([r, click](int by, int) { sdlStepPick(click, r, by); });
    if (open)
        iconButton(c, {r.right + scale(4), r.top, r.right + scale(4 + stardraft::kit::kIconBox), r.bottom}, UiIcon::OpenExternal, std::move(open), L"Open it",
                   kitpaint::Tone::Primary);
}
// A small button: text width + 20, at most 24 high, in the middle of the row (ui::smallButton). Its right edge.
int smallButton(draw::Canvas& c, int x, int y, int h, const std::wstring& text, std::function<void()> click, const std::wstring& tip = L"") {
    const draw::Rect r = kitpaint::smallButtonRect(c, x, y, h, text);
    kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, sdlFormHot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
    sdlFormArea(r, std::move(click), tip, true);
    return r.right;
}
// A bare icon button (ui::iconButton, Icon::Bare).
void iconButton(draw::Canvas& c, draw::Rect r, kitpaint::Ico g, std::function<void()> click, const std::wstring& tip, kitpaint::Tone tone, bool enabled) {
    r = kitpaint::square(r);
    kitpaint::drawIconFace(c, r, g, tone, false, enabled && sdlFormHot(r), enabled);
    sdlFormArea(r, enabled ? std::move(click) : nullptr, tip, enabled);
}
// A link (ui::link); its right edge.
int link(draw::Canvas& c, int x, int y, int h, const std::wstring& text, std::function<void()> click, const std::wstring& tip,
         kitpaint::Tone tone = kitpaint::Tone::Primary) {
    const draw::Rect r{x, y, x + c.measure(text), y + h};
    kitpaint::drawLinkFace(c, r, text, tone, sdlFormHot(r));
    sdlFormArea(r, std::move(click), tip, true);
    return r.right;
}
// A check box with its label (ui::check).
void check(draw::Canvas& c, draw::Rect r, const std::wstring& label, bool on, std::function<void()> click, const std::wstring& tip) {
    const int s = scale(14);
    const draw::Rect b{r.left, (r.top + r.bottom - s) / 2, r.left + s, (r.top + r.bottom - s) / 2 + s};
    const bool over = sdlFormHot(r);
    kitpaint::drawCheckMark(c, b, on, over, true);
    c.text({b.right + scale(8), r.top, r.right, r.bottom}, label, on || over ? kText : kDim, draw::kMiddle | draw::kEllipsis);
    sdlFormArea(r, std::move(click), tip, true);
}
// The entry's title, with the Reset link after its line when it is changed (ui::title).
int title(draw::Canvas& c, const kitpaint::FormLayout& l, int y, const std::wstring& text, const std::wstring& sub, bool changed, std::function<void()> reset,
          std::optional<UiIcon> kind, draw::Image icon = {}, const std::wstring& resetTip = L"Reset to game values") {
    const kitpaint::TitleLayout t = kitpaint::drawTitle(c, l.x0, y, l.colRight + l.picW, icon, kind.has_value(), kind.value_or(UiIcon::Data), text, sub, changed);
    if (t.hasLine && changed && reset)
        link(c, t.line.left + c.measure(t.lineText), t.line.top, t.line.bottom - t.line.top, L"Reset", std::move(reset), resetTip);
    return t.next;
}
void fieldLabel(draw::Canvas& c, const kitpaint::FormLayout& l, int y, const std::wstring& name, bool changed) {
    kitpaint::drawFieldLabel(c, {l.x0, y, l.x0 + l.labelW, y + l.rowH}, name, changed);
}

}  // namespace sdlx

// The number boxes of the forms that are no .dat fields: as a field's (DAT-30, DAT-31), with the form's number entry.
struct SdlNumberBox {
    std::string id;
    draw::Rect r;
    long long value = 0, min = 0, max = 0;
    std::function<void(long long)> set;
};
struct {
    std::vector<SdlNumberBox> boxes;  // of the last paint, in its order (Tab goes through them)
    std::string typing;               // the box that the entry is on
} gSdlNumbers;
const SdlNumberBox* sdlNumberOf(const std::string& id) {
    for (const SdlNumberBox& b : gSdlNumbers.boxes)
        if (b.id == id) return &b;
    return nullptr;
}
void sdlNumbersPainted() { gSdlNumbers.boxes.clear(); }
bool sdlNumberTyping() { return !gSdlNumbers.typing.empty(); }
void sdlNumberCancel() { gSdlNumbers.typing.clear(); }
void sdlNumberPlace() {
    if (!sdlNumberTyping()) return;
    const SdlNumberBox* b = sdlNumberOf(gSdlNumbers.typing);
    if (!b) return sdlNumberCancel(), sdlDataHide(gSdlDataEntry);  // (the box went)
    gSdlDataEntry.setFrame({b->r.left + scale(2), b->r.top + scale(3), b->r.right - scale(2), b->r.bottom - scale(3)});
}
void sdlNumberType(const std::string& id) {
    sdlDataCommitEdit();
    const SdlNumberBox* b = sdlNumberOf(id);
    if (!b) return;
    gSdlNumbers.typing = id;
    gSdlDataEntry.setText(std::to_wstring(b->value));
    gSdlDataEntry.setVisible(true);
    sdlNumberPlace();
    gSdlDataEntry.focus(), gSdlDataEntry.select();
    gSdlDataForm.invalidate();
}
bool sdlNumberCommit() {
    const std::string id = std::exchange(gSdlNumbers.typing, {});
    const std::wstring text = gSdlDataEntry.text();
    sdlDataHide(gSdlDataEntry);
    const SdlNumberBox* b = sdlNumberOf(id);
    if (!b || text.empty()) return true;
    const size_t digits = text[0] == L'-' ? 1 : 0;
    wchar_t* end = nullptr;
    const long long typed = std::wcstoll(text.c_str(), &end, text.compare(digits, 2, L"0x") == 0 ? 16 : 10);
    if (digits >= text.size() || *end) return setMessage(L"Not a number: " + text), false;
    const long long v = std::clamp(typed, b->min, b->max), was = b->value;
    const auto set = b->set;  // (a copy: the change can paint)
    if (v != was) set(v);
    gSdlDataForm.invalidate();
    return true;
}
void sdlNumberTab(int by) {
    const auto& all = gSdlNumbers.boxes;
    std::string next;
    for (int i = 0, n = int(all.size()); i < n; ++i)
        if (all[size_t(i)].id == gSdlNumbers.typing) next = all[size_t((i + by + n) % n)].id;
    if (sdlDataCommitEdit() && !next.empty()) shellPost([next] { sdlNumberType(next); });  // (after a paint: with the new values)
}

namespace sdlx {

// A number: typed after a click, its arrows and the wheel step it by one (Shift: 10). `id`: its own name on the form.
// While it is typed, its range shows after it when there is room to `right`.
void numberBox(draw::Canvas& c, draw::Rect r, const std::string& id, long long value, long long min, long long max, bool changed, std::function<void(long long)> set,
               int right = 0, const std::wstring& tip = L"") {
    const bool typed = gSdlNumbers.typing == id;
    kitpaint::drawFieldBox(c, r, typed ? kitpaint::Field::Focus : changed ? kitpaint::Field::Changed : sdlFormHot(r) ? kitpaint::Field::Hot : kitpaint::Field::Normal);
    c.text({r.left + scale(6), r.top, kitpaint::numberArrowsRect(r).left - scale(4), r.bottom}, std::to_wstring(value), changed ? kGood : kText, draw::kMiddle | draw::kRight);
    if (typed && right > r.right) c.text({r.right + scale(8), r.top, right, r.bottom}, std::to_wstring(min) + tr(L" to ") + std::to_wstring(max), kDim, draw::kMiddle | draw::kEllipsis);
    const auto step = [value, min, max, set](long long by) {
        if (const long long v = std::clamp(value + by, min, max); v != value) set(v), gSdlDataForm.invalidate();
    };
    sdlFormAreaCursor(r, [id] { sdlNumberType(id); }, tip, draw::Cursor::IBeam);
    sdlFormStep([step](int by, int mods) { step((mods & draw::kShift ? 10 : 1) * by); });
    draw::Rect up, down;
    kitpaint::numberArrowHalves(r, up, down);
    if (!typed) {
        kitpaint::drawNumberArrows(c, r, sdlFormHot(r), sdlFormHot(up), sdlFormHot(down));
        for (int k = 0; k < 2; ++k)
            sdlFormArea(k ? down : up, [step, k] {
                draw::Host* h = gSdlDataForm.host();
                step((h && (h->modifiers() & draw::kShift) ? 10 : 1) * (k ? -1 : 1));
            }, L"", false);
    }
    gSdlNumbers.boxes.push_back({id, r, value, min, max, std::move(set)});
}

}  // namespace sdlx

void sdlFormDrag(draw::Rect r, std::function<void(draw::Point)> drag, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor,
                 std::function<void()> release);
void sdlReorderRow(draw::Canvas& c, const std::string& list, draw::Rect row, int index, std::function<void(int, int)> moved);
void sdlReorderDropLine(draw::Canvas& c, const std::string& list);
kitpaint::FormLayout sdlFormLayout();
// The frame of a picture in the form: a slider and the number, both with the wheel, and the arrow keys while the form has
// the focus (sdlFrameKey).
struct {
    int tab = -1, entry = -1;
    std::map<std::string, int> frames;  // of each slider of the entry (the overlay file can have fewer frames than the graphics)
} gSdlFrame;
void sdlFrameCount(const std::string& id, int frames) {
    const int tab = dataState().datTab, entry = dataState().entry;
    if (gSdlFrame.tab != tab || gSdlFrame.entry != entry) gSdlFrame.tab = tab, gSdlFrame.entry = entry, gSdlFrame.frames.clear();
    gSdlFrame.frames[id] = frames;
}
void sdlFrameSet(int frame, int frames) {
    if (frames < 1) return;
    gDataArt.frame = std::clamp(frame, 0, frames - 1);
    gSdlDataForm.invalidate();
}
bool sdlFrameKey(const draw::KeyEvent& e) {
    const int by = e.key == draw::Key::Right ? 1 : e.key == draw::Key::Left ? -1 : 0;
    if (!by || (e.mods & (draw::kCtrl | draw::kAlt)) || !dataState().mod || (dataTabName(dataState().datTab) != "images" && dataState().datTab != interfaceTab()) || gSdlDataEntry.visible() || gSdlFrame.tab != dataState().datTab || gSdlFrame.entry != dataState().entry) return false;
    int frames = 0;
    for (const auto& [id, n] : gSdlFrame.frames) frames = std::max(frames, n);
    if (frames < 2) return false;
    return sdlFrameSet(gDataArt.frame + by * (e.mods & draw::kShift ? 10 : 1), frames), true;
}
namespace sdlx {
void frameSlider(draw::Canvas& c, const kitpaint::FormLayout& l, int y, int colRight, const std::string& id, int frame, int frames) {
    sdlFrameCount(id, frames);
    fieldLabel(c, l, y, tr(L"Frame"), false);
    const std::wstring of = L"/ " + std::to_wstring(std::max(0, frames - 1));
    const int boxW = scale(64), numW = boxW + scale(6) + c.measure(L"/ 0000"), x0 = l.x0 + l.labelW + scale(8), x1 = std::min(colRight, x0 + scale(290)) - numW - scale(16), cy = y + l.rowH / 2;
    if (x1 - x0 > scale(40)) {
        const draw::Rect track{x0 - scale(8), y, x1 + scale(8), y + l.rowH};
        kitpaint::drawSliderFace(c, x0, x1, cy, frames > 1 ? float(frame) / float(frames - 1) : 0.0f, sdlFormHot(track));
        sdlFormDrag(track, [x0, x1, frames](draw::Point p) {
            if (gSdlDataEntry.visible()) sdlDataCommitEdit();
            sdlFrameSet(int(std::lround(double(p.x - x0) * (frames - 1) / std::max(1, x1 - x0))), frames);
        }, nullptr, L"", draw::Cursor::Hand, [] {});
        sdlFormStep([frame, frames](int by, int mods) { sdlFrameSet(frame + (mods & draw::kShift ? 10 : 1) * by, frames); });
    }
    const draw::Rect box{x1 + scale(16), y + scale(2), x1 + scale(16) + boxW, y + l.rowH - scale(2)};
    numberBox(c, box, id, frame, 0, std::max(0, frames - 1), false, [frames](long long v) { sdlFrameSet(int(v), frames); });
    c.text({box.right + scale(6), y, box.right + scale(6) + c.measure(L"/ 0000"), y + l.rowH}, of, kDim, draw::kMiddle);
}
}  // namespace sdlx
#include "sdl_data_art.inc"  // a mod's graphics
#include "sdl_data_sounds.inc"  // a mod's sounds
#include "sdl_data_wires.inc"  // a mod's wireframes
#include "sdl_data_interface.inc"  // a mod's cursors, resource icons and player colors
#include "sdl_data_overlays.inc"  // a mod's overlay positions

kitpaint::FormLayout sdlFormLayout() { return kitpaint::formLayout(gSdlDataForm.width()); }

// --- The Requirements section: the core's paint on the kit faces -------------------------------------------------------

// The program's side of paintRequirementList (core/views_data_requirements_paint.inc), as data_extras.inc's
// WinRequirements: the kit faces, the list picker and the form's click areas. It lives as long as the click areas.
struct SdlRequirements final : RequirementsPaintHost {
    draw::Canvas* c = nullptr;
    draw::Canvas& canvas() override { return *c; }
    Requirements& reqs() override { return dataExtras().reqs; }
    void edited() override { sdlExtrasChanged(); }
    bool hot(draw::Rect r) override { return sdlFormHot(r); }
    void hit(draw::Rect r, std::function<void()> click, const std::wstring& tip, bool hand) override { sdlFormArea(r, std::move(click), tip, hand); }
    bool choose(const std::wstring& prompt, std::vector<ListPickItem> items, const std::string& current, draw::Rect box, std::string& out) override {
        return sdlChoose(prompt, items, current, out, box);
    }
    bool stepping() const override { return gSdlChooseStep.on; }
    std::vector<ListPickItem> valueItems(const char* kind) override { return entryItems(kind ? kind : ""); }
    void pickBox(draw::Rect r, const std::wstring& text, bool changed, std::function<void(draw::Rect)> click) override {
        sdlx::pickBox(*c, r, text, changed, std::move(click));
    }
    void valueBox(draw::Rect r, const char* kind, int v, std::function<void(draw::Rect)> click) override {
        sdlx::pickBox(*c, r, argName(kind, v), false, std::move(click), L"", v, sdlDataImage(dataArgPicture(kind, v)), openEntry(kind, v));
    }
    void numberBox(draw::Rect r, const std::string& id, int v, int min, int max, std::function<void(int)> set) override {
        sdlx::numberBox(*c, r, id, v, min, max, false, [set](long long n) { set(int(n)); }, r.right + scale(160));
    }
    void change(int kind, int entry, RequirementList list) { reqs().set(kind, entry, std::move(list)), edited(); }
    // The right button: a step's own items (`step` 0 or more), then the list's.
    void menu(draw::Point at, int kind, int entry, int step) {
        std::vector<kit::MenuItem> items;
        const auto item = [&items](const std::wstring& label, UiIcon icon, bool enabled, std::function<void()> run) {
            items.emplace_back();
            items.back().label = label, items.back().icon = int(icon), items.back().enabled = enabled, items.back().run = std::move(run);
        };
        const RequirementList list = reqs().list(kind, entry);
        const int n = int(list.ops.size());
        if (step >= 0 && step < n) {
            const auto now = [this, kind, entry] { return reqs().list(kind, entry); };
            item(tr(L"Duplicate step"), UiIcon::Duplicate, true, [this, now, kind, entry, step] { change(kind, entry, requirementWithCopy(now(), size_t(step))); });
            item(tr(L"Move up"), UiIcon::MoveUp, step > 0, [this, now, kind, entry, step] { change(kind, entry, requirementWithMove(now(), step, step - 1)); });
            item(tr(L"Move down"), UiIcon::MoveDown, step + 1 < n, [this, now, kind, entry, step] { change(kind, entry, requirementWithMove(now(), step, step + 1)); });
            item(tr(L"Remove step"), UiIcon::Delete, true, [this, now, kind, entry, step] { change(kind, entry, requirementWithoutStep(now(), size_t(step))); });
            items.emplace_back(), items.back().separator = true;
        }
        item(tr(L"Copy requirements"), UiIcon::Copy, true, [list] { gRequirementClip = {true, list}; });
        item(tr(L"Paste requirements"), UiIcon::Paste, requirementCanPaste(gRequirementClip, kind, reqs().mod()), [this, kind, entry] { change(kind, entry, gRequirementClip.list); });
        sdlPopupMenu(gSdlDataForm, at, std::move(items), L"Requirements");
    }
    void listArea(draw::Rect r, int kind, int entry) override {
        sdlFormArea(r, nullptr, L"", false);
        sdlFormMenu([this, kind, entry](draw::Point at) { menu(at, kind, entry, -1); });
    }
    static std::string rowsOf(int kind) { return "requirements " + std::to_string(kind); }
    void stepRow(draw::Rect row, int kind, int entry, int step) override {
        sdlFormArea(row, nullptr, L"", false);
        sdlFormMenu([this, kind, entry, step](draw::Point at) { menu(at, kind, entry, step); });
        sdlReorderRow(*c, rowsOf(kind), row, step, [this, kind, entry](int from, int to) { change(kind, entry, requirementWithMove(reqs().list(kind, entry), from, to)); });
    }
    void stepRowEnd(draw::Rect row, int kind, int entry, int step) override {  // (on the row under the mouse: duplicate, remove)
        if (!sdlFormHot(row)) return;
        const int w = scale(stardraft::kit::kIconBox), top = row.top + (scale(26) - w) / 2;
        sdlx::iconButton(*c, {row.right - 2 * w, top, row.right - w, top + w}, UiIcon::Duplicate, [this, kind, entry, step] { change(kind, entry, requirementWithCopy(reqs().list(kind, entry), size_t(step))); }, tr(L"Duplicate step"));
        sdlx::iconButton(*c, {row.right - w, top, row.right, top + w}, UiIcon::Close, [this, kind, entry, step] { change(kind, entry, requirementWithoutStep(reqs().list(kind, entry), size_t(step))); }, tr(L"Remove step"), kitpaint::Tone::Danger);
    }
    void stepRowsEnd(int kind) override { sdlReorderDropLine(*c, rowsOf(kind)); }
    int linkButton(int x, int y, int h, const std::wstring& text, std::function<void()> click) override {
        return sdlx::smallButton(*c, x, y, h, text, std::move(click));
    }
    void fillAlpha(draw::Rect r, draw::Color col, uint8_t alpha) override { c->fill(r, col, alpha); }
};
SdlRequirements gSdlRequirements;

// The requirement lists of the open entry, for the .dat forms that have them.
int sdlPaintRequirements(draw::Canvas& c, const std::string& dat, int entry, int y) {
    const kitpaint::FormLayout l = sdlFormLayout();
    gSdlRequirements.c = &c;
    for (int k = 0; k < Requirements::kKinds; ++k)
        if (Requirements::kind(k).dat == dat && entry < dataExtras().reqs.entries(k))
            y = paintRequirementList(gSdlRequirements, RequirementLayout{l.x0, l.labelW, l.rowH, l.colRight}, k, entry, y);
    return y;
}

// --- The Strings tab ---------------------------------------------------------------------------------------------------

// The editor: the core's game text view (core/views_game_text.inc), a child of the form (sdl_data.inc adds it).
GameTextSpec sdlStringsTextSpec() {
    GameTextSpec s;
    s.palette = TextPalette::Game, s.multiline = true, s.align = true;
    return s;
}
GameTextView gSdlStringsText(sdlStringsTextSpec());

// The editor's text goes in (once it changed): the string keeps its button prefix.
void sdlStringsCommit() {
    DataExtrasModel& x = dataExtras();
    if (x.textFor < 1 || !x.textDirty || x.textFor > x.strings.count()) return;
    x.textDirty = false;
    const int id = x.textFor;
    const std::string text = stringEditCommit(x.strings.text(id - 1), gSdlStringsText.bytes());
    if (text == x.strings.text(id - 1)) return;
    x.strings.set(id - 1, text);
    sdlExtrasChanged();
}

void modLanguageFace(draw::Canvas& c, draw::Rect r, bool over);  // (core/views_mod_language.inc)
void modLanguageAsk(const draw::View& from, draw::Rect r);
// The language of a mod's texts: always on the tabs Strings and SFX data, on the others while one is selected (their names are in it).
void sdlPaintLanguageRow(draw::Canvas& c, int& y) {
    if (!dataState().mod || !dataExtras().strings.mod()) return;
    const kitpaint::FormLayout l = sdlFormLayout();
    const draw::Rect r{l.x0 + l.labelW, y + scale(2), std::min(l.colRight, l.x0 + l.labelW + scale(320)), y + l.rowH - scale(2)};
    sdlx::fieldLabel(c, l, y, L"Language", false);
    modLanguageFace(c, r, sdlFormHot(r));
    sdlFormArea(r, [r] { modLanguageAsk(gSdlDataForm, r), sdlDataRebuildList(), sdlDataRepaint(); }, L"", true);
    y += l.rowH + scale(8);
}

// The Strings tab's form (the Windows program's paintStringsForm), from y down.
void sdlPaintStringsForm(draw::Canvas& c, int& y) {
    DataExtrasModel& x = dataExtras();
    const kitpaint::FormLayout l = sdlFormLayout();
    const int id = std::clamp(dataState().entry, 1, x.strings.count());
    const std::string raw = x.strings.text(id - 1);
    const bool one = dataState().mod && !modLanguageOf(dataState().mod->folder()).empty();
    const auto all = modTextOfAll(id - 1);
    y = sdlx::title(c, l, y, stringLine(raw), (dataState().mod ? tr(L"stat_txt.json string ") : tr(L"stat_txt.tbl string ")) + std::to_wstring(id), one ? all.has_value() : x.strings.changed(id - 1), [id, one] {
        if (const auto text = modTextOfAll(id - 1)) dataExtras().strings.set(id - 1, *text);
        else if (!one) dataExtras().strings.reset(id - 1);
        dataExtras().textFor = -1;
        sdlExtrasChanged();
    }, UiIcon::DatStrings, {}, one ? tr(L"Use the text for all languages") : L"Reset to game values");
    sdlPaintLanguageRow(c, y);
    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, L"Text", x.strings.changed(id - 1));
    // The preview: a picture, in the right column (above the fields when narrow).
    std::string previewRaw = raw;
    if (x.textDirty && x.textFor == id) previewRaw = stringEditCommit(raw, gSdlStringsText.bytes());
    int picBottom;
    {
        const int lines = 1 + int(std::count(previewRaw.begin(), previewRaw.end(), '\n'));
        const draw::Rect pb{l.picX, y, l.picX + std::min(l.picW, scale(420)), y + std::max(scale(60), lines * (c.metrics().height + scale(2)) + scale(16))};
        c.fill(pb, draw::rgb(8, 8, 10));
        c.roundBox(pb, draw::kNone, draw::rgb(60, 64, 70), float(scale(4)));
        drawGameText(c, {pb.left + scale(10), pb.top + scale(8), pb.right - scale(10), pb.bottom}, previewRaw, draw::rgb(208, 208, 208));
        {  // which box is which: this one is the game's look (in the small font)
            const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
            c.text({pb.left + scale(10), pb.bottom - scale(18), pb.right - scale(8), pb.bottom - scale(3)}, L"Game preview", draw::rgb(120, 124, 130),
                   draw::kMiddle | draw::kRight);
            c.setFont(of);
        }
        sdlFormArea(pb, nullptr, L"Game preview: the text as the game shows it", false);
        picBottom = pb.bottom;
    }
    if (!l.twoCol) y = picBottom + scale(12);
    // A button's text (the one shown when it can be used): its hotkey and type as fields of their own.
    if (stringIsButtonText(x.buttons, id, raw)) {
        const StringButtonParts bp = stringButtonParts(raw);
        const std::string& stockRaw = x.strings.stock(id - 1);
        const bool hotChanged = buttonPrefix(stockRaw) != bp.has || (bp.has && stockRaw[0] != bp.hot),
                   typeChanged = buttonPrefix(stockRaw) != bp.has || (bp.has && stockRaw[1] != raw[1]);
        auto setPrefix = [id](char h, int type) {
            DataExtrasModel& e = dataExtras();
            e.strings.set(id - 1, stringWithButtonPrefix(e.strings.text(id - 1), h, type));
            e.textFor = -1;
            sdlExtrasChanged();
        };
        sdlx::fieldLabel(c, l, y, L"Hotkey", hotChanged);
        sdlx::pickBox(c, {l.x0 + l.labelW, y + scale(2), l.x0 + l.labelW + scale(320), y + l.rowH - scale(2)}, stringHotkeyText(bp), hotChanged,
                      [setPrefix, bp](draw::Rect box) {
                          std::vector<ListPickItem> items;
                          for (char ch = 'A'; ch <= 'Z'; ++ch) items.push_back({std::wstring(1, wchar_t(ch)), L"", std::string(1, char(std::tolower(ch)))});
                          for (char ch = '0'; ch <= '9'; ++ch) items.push_back({std::wstring(1, wchar_t(ch)), L"", std::string(1, ch)});
                          items.push_back({L"Esc", L"", std::string(1, char(27))});
                          std::string picked;
                          if (sdlChoose(L"Hotkey", items, bp.has ? std::string(1, char(std::tolower(uint8_t(bp.hot)))) : "", picked, box) && !picked.empty()) setPrefix(picked[0], bp.type);
                      },
                      L"The key that presses the button");
        y += l.rowH;
        sdlx::fieldLabel(c, l, y, L"Type", typeChanged);
        sdlx::pickBox(c, {l.x0 + l.labelW, y + scale(2), l.x0 + l.labelW + scale(320), y + l.rowH - scale(2)}, stringButtonTypeName(bp.has ? bp.type : -1),
                      typeChanged,
                      [setPrefix, bp](draw::Rect box) {
                          std::vector<ListPickItem> items;
                          for (int t = 0; t < 6; ++t) items.push_back({stringButtonTypeName(t), L"", std::to_string(t)});
                          std::string picked;
                          if (sdlChoose(L"Type", items, bp.has ? std::to_string(bp.type) : "", picked, box)) setPrefix(bp.has ? bp.hot : 'a', std::stoi(picked));
                      },
                      L"The kind of button. For a unit, an upgrade or a technology, the game's tooltip shows the cost.", bp.has ? bp.type : -1);
        y += l.rowH + scale(8);
    }
    // The text: the editor over the field column (Preview: the text in the game's colors; Raw: the codes as <XX>).
    const draw::Rect er{l.x0, y, l.colRight, y + gameTextHeight(c, sdlStringsTextSpec(), l.colRight - l.x0, scale(120))};
    if (x.textFor != id) {
        x.textFor = id;
        gSdlStringsText.setBytes(stringEditBody(raw));
        x.textDirty = false;
    }
    gSdlStringsText.setFrame(er);
    gSdlStringsText.setColors(draw::rgb(184, 184, 232), draw::rgb(0x11, 0x11, 0x11));  // (main.cpp's kRichDefault and kRichBack, the dark theme's)
    gSdlStringsText.setChanged(x.strings.changed(id - 1));
    gSdlStringsText.setVisible(true);
    y = er.bottom + scale(10);
    // Room: the game copies the strings over its own. (A mod's file has no limit.)
    gSdlRequirements.c = &c;
    if (!dataState().mod) y = requirementCapacityBar(gSdlRequirements, RequirementLayout{l.x0, l.labelW, l.rowH, l.colRight}, y, x.strings.build().size(), x.strings.capacity(),
                               L"Size of all strings together. The game has room for at most the number after the slash.");
    if (l.twoCol) y = std::max(y, picBottom);
    y += scale(14);
}

// --- The Buttons tab ---------------------------------------------------------------------------------------------------

// The set takes `bs`, and `sel` is the selected button.
void sdlSetButtons(int set, std::vector<Button> bs, int sel) {
    if (dataState().mod && bs.size() > size_t(ButtonSets::kMostButtons)) return setMessage(tr(L"A button set can have 255 buttons"));
    dataExtras().button = dataExtras().buttons.arrange(bs, sel);
    if (bs == dataExtras().buttons.set(set)) return gSdlDataForm.invalidate();
    dataExtras().buttons.set(set, std::move(bs));
    sdlExtrasChanged();
}

// A part of the form that the mouse drags (sdl_data.inc): `drag` while the mouse is held, `click` when it was not
// dragged; `release` (null: the drag changed the entry, which is saved) when the mouse is let go after a drag.
void sdlFormDrag(draw::Rect r, std::function<void(draw::Point)> drag, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor,
                 std::function<void()> release = nullptr);

// A row that the mouse drags to another place in its list (the Windows kit's ui::reorderRow): the grip at its left
// on the row under the mouse; while it is dragged, the line where it goes (sdlReorderDropLine). `moved(from, to)`
// when it is let go in another place.
struct SdlReorder {
    std::string list;
    int from = -1, to = -1, count = -1;  // count: the rows when the drag began (it ends when the list changes)
    std::map<std::string, std::vector<draw::Rect>> rows;
} gSdlReorder;
void sdlReorderRow(draw::Canvas& c, const std::string& list, draw::Rect row, int index, std::function<void(int, int)> moved) {
    auto& rows = gSdlReorder.rows[list];
    if (index == 0) rows.clear();
    rows.push_back(row);
    const bool dragging = gSdlReorder.list == list && gSdlReorder.from >= 0;
    if (dragging && gSdlReorder.from == index) c.fill(row, kSel, 160);
    if (sdlFormHot(row) || (dragging && gSdlReorder.from == index))
        kitpaint::drawGrip(c, row.left + scale(5), (row.top + row.bottom) / 2 - scale(6), dragging && gSdlReorder.from == index);
    sdlFormDrag({row.left, row.top, row.left + scale(18), row.bottom},
                [list, index](draw::Point pt) {
                    const auto& rs = gSdlReorder.rows[list];
                    if (gSdlReorder.count < 0) gSdlReorder.count = int(rs.size());
                    if (gSdlReorder.count != int(rs.size())) {
                        gSdlReorder.from = -1;
                        return gSdlDataForm.invalidate();
                    }
                    int to = int(rs.size());
                    for (size_t i = 0; i < rs.size(); ++i)
                        if (pt.y < (rs[i].top + rs[i].bottom) / 2) {
                            to = int(i);
                            break;
                        }
                    gSdlReorder.list = list, gSdlReorder.from = index, gSdlReorder.to = to;
                    gSdlDataForm.invalidate();
                },
                nullptr, L"Drag to move", draw::Cursor::SizeAll,
                [moved, list] {
                    int from = std::exchange(gSdlReorder.from, -1);
                    const int to = gSdlReorder.to;
                    if (std::exchange(gSdlReorder.count, -1) != int(gSdlReorder.rows[list].size())) from = -1;
                    gSdlReorder.list.clear();
                    if (from < 0 || to == from || to == from + 1) return;
                    moved(from, to > from ? to - 1 : to);
                });
}
// After the list's rows: the line where the dragged row goes.
void sdlReorderDropLine(draw::Canvas& c, const std::string& list) {
    if (gSdlReorder.list != list || gSdlReorder.from < 0) return;
    const auto& rs = gSdlReorder.rows[list];
    if (rs.empty()) return;
    const int to = std::clamp(gSdlReorder.to, 0, int(rs.size()));
    const int y = to < int(rs.size()) ? rs[size_t(to)].top : rs.back().bottom;
    kitpaint::drawDropLine(c, rs.front().left, rs.front().right, y);
}

// What can be done with a button of the open set: the row's icons, its menu and the keys.
enum class ButtonDo { Duplicate, Copy, Cut, Paste, Up, Down, Remove };
struct {
    bool has = false;
    Button button;
    std::wstring of;  // the project or the mod it is of (its strings and icons are numbers there)
} gSdlButtonClip;
std::wstring sdlButtonSource() {
    const DataModel& d = dataState();
    return d.mod ? d.mod->folder().wstring() : d.project ? d.project->folder().wstring() : L"";
}
int sdlButtonSet() { return std::clamp(dataState().entry, 0, dataExtras().buttons.count() - 1); }
bool sdlButtonCan(ButtonDo what, int i) {
    const auto& bs = dataExtras().buttons.set(sdlButtonSet());
    if (what == ButtonDo::Paste) return gSdlButtonClip.has && gSdlButtonClip.of == sdlButtonSource();
    return i >= 0 && i < int(bs.size()) && (what != ButtonDo::Up || buttonCanSwap(dataExtras().buttons, bs, i, -1)) && (what != ButtonDo::Down || buttonCanSwap(dataExtras().buttons, bs, i, 1));
}
// A copy after button `i` (-1: at the end), in its own place on the card when that is free, else in a free one.
void sdlButtonInsert(Button b, int i) {
    auto bs = dataExtras().buttons.set(sdlButtonSet());
    if (!buttonsAtPlace(bs, b.pos).empty()) b.pos = buttonFreePlace(bs);
    const int at = i >= 0 && i < int(bs.size()) ? i + 1 : int(bs.size());
    bs.insert(bs.begin() + at, b);
    sdlSetButtons(sdlButtonSet(), std::move(bs), at);
}
void sdlButtonDo(ButtonDo what, int i) {
    if (!sdlButtonCan(what, i)) return;
    const int set = sdlButtonSet();
    auto bs = dataExtras().buttons.set(set);
    int sel = i;
    switch (what) {
    case ButtonDo::Duplicate: return sdlButtonInsert(bs[size_t(i)], i);
    case ButtonDo::Paste: return sdlButtonInsert(gSdlButtonClip.button, i);
    case ButtonDo::Copy:
    case ButtonDo::Cut:
        gSdlButtonClip.has = true, gSdlButtonClip.button = bs[size_t(i)], gSdlButtonClip.of = sdlButtonSource();
        if (what == ButtonDo::Copy) return setMessage(tr(L"Copied the button"));
        sel = buttonRemoveAt(bs, i);
        break;
    case ButtonDo::Up: sel = buttonSwapWith(bs, i, -1); break;
    case ButtonDo::Down: sel = buttonSwapWith(bs, i, 1); break;
    case ButtonDo::Remove: sel = buttonRemoveAt(bs, i); break;
    }
    sdlSetButtons(set, std::move(bs), sel);
}
void sdlButtonMenu(draw::Point at) {
    struct Item {
        const wchar_t *label, *keys;
        UiIcon icon;
        ButtonDo what;
    };
    static const Item all[] = {{L"Duplicate", L"Ctrl+D", UiIcon::Duplicate, ButtonDo::Duplicate}, {L"Cut", L"Ctrl+X", UiIcon::Cut, ButtonDo::Cut},
                               {L"Copy", L"Ctrl+C", UiIcon::Copy, ButtonDo::Copy},                {L"Paste", L"Ctrl+V", UiIcon::Paste, ButtonDo::Paste},
                               {L"Move up", L"Alt+Up", UiIcon::MoveUp, ButtonDo::Up},             {L"Move down", L"Alt+Down", UiIcon::MoveDown, ButtonDo::Down},
                               {L"Remove", L"Del", UiIcon::Delete, ButtonDo::Remove}};
    const int i = dataExtras().button;
    std::vector<kit::MenuItem> items;
    for (const Item& it : all) {
        items.emplace_back();
        items.back().label = tr(it.label), items.back().shortcut = it.keys, items.back().icon = int(it.icon), items.back().enabled = sdlButtonCan(it.what, i);
        items.back().run = [what = it.what, i] { sdlButtonDo(what, i); };
    }
    gSdlDataForm.invalidate();
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"Buttons");
}
// The keys while the form has the focus on the Buttons tab.
bool sdlButtonsKey(const draw::KeyEvent& e) {
    if (dataState().datTab != buttonsTab() || gSdlDataEntry.visible()) return false;
    const bool ctrl = (e.mods & draw::kCtrl) != 0, alt = (e.mods & draw::kAlt) != 0, shift = (e.mods & draw::kShift) != 0;
    ButtonDo what;
    if (ctrl && !alt && !shift && int(e.key) == 'D') what = ButtonDo::Duplicate;
    else if (ctrl && !alt && !shift && int(e.key) == 'C') what = ButtonDo::Copy;
    else if (ctrl && !alt && !shift && int(e.key) == 'X') what = ButtonDo::Cut;
    else if (ctrl && !alt && !shift && int(e.key) == 'V') what = ButtonDo::Paste;
    else if (!ctrl && alt && e.key == draw::Key::Up) what = ButtonDo::Up;
    else if (!ctrl && alt && e.key == draw::Key::Down) what = ButtonDo::Down;
    else if (!ctrl && !alt && !shift && e.key == draw::Key::Delete) what = ButtonDo::Remove;
    else return false;
    sdlButtonDo(what, dataExtras().button);
    return true;
}
// A button of a set that is picked, then one of its buttons: the open set gets a copy of it.
void sdlButtonFromSet(draw::Rect under) {
    std::string set, pick;
    if (!sdlChoose(tr(L"Button set"), entryItems("buttons"), std::to_string(sdlButtonSet()), set, under)) return;
    const std::vector<Button> bs = dataExtras().buttons.set(std::stoi(set));
    std::vector<ListPickItem> items;
    for (size_t i = 0; i < bs.size(); ++i)
        items.push_back({buttonRowTextFrom(bs[i], bs[i].enabledString ? statString(bs[i].enabledString) : L""), L"", std::to_string(i), "icons", int(bs[i].icon)});
    if (items.empty()) return setMessage(tr(L"This button set has no buttons"));
    if (sdlChoose(tr(L"Button"), items, "", pick, under)) sdlButtonInsert(bs[size_t(std::stoi(pick))], -1);
}

// The command card: 3 x 3 cells, each with its button's icon (its number when it has none). Click selects
// (again: the next button in that place); drag to another cell moves the selected button; an empty cell adds a button
// there. Returns its height.
int sdlPaintCommandCard(draw::Canvas& c, int set, int x, int y, int cell) {
    DataExtrasModel& xs = dataExtras();
    const auto& bs = xs.buttons.set(set);
    const int gap = scale(4);
    const draw::Rect card{x, y, x + 3 * cell + 4 * gap, y + 3 * cell + 4 * gap};
    c.fill(card, draw::rgb(14, 14, 16));
    kitpaint::drawBox(c, card, draw::kNone, kBorder);
    for (int p = 1; p <= 9; ++p) {
        draw::Rect cr{x + gap + (p - 1) % 3 * (cell + gap), y + gap + (p - 1) / 3 * (cell + gap), 0, 0};
        cr.right = cr.left + cell, cr.bottom = cr.top + cell;
        const std::vector<int> here = buttonsAtPlace(bs, p);
        const bool sel = std::find(here.begin(), here.end(), xs.button) != here.end();
        const bool hot = sdlFormHot(cr);
        c.fill(cr, sel ? kSel : hot ? draw::rgb(36, 39, 44) : draw::rgb(26, 28, 32));
        c.roundBox(cr, draw::kNone, sel ? kAccent : draw::rgb(48, 52, 58), float(scale(4)), sel ? 2 : 1);
        if (!here.empty()) {
            const int shown = sel ? xs.button : here[0];
            if (const draw::Image icon = sdlDataImage(dataRefPicture("icons", bs[size_t(shown)].icon)))
                c.fitted(icon, {cr.left + scale(5), cr.top + scale(5), cr.right - scale(5), cr.bottom - scale(5)});
            else c.text(cr, std::to_wstring(shown), sel ? kAccent : kitpaint::kPictureText, draw::kMiddle | draw::kCenter);
            if (here.size() > 1) {  // more than one button here: the game shows the first whose condition holds; a dot each, in order
                const int d = scale(5), dg = scale(3), w = int(here.size()) * (d + dg) - dg;
                for (size_t j = 0; j < here.size(); ++j) {
                    const int dx = (cr.left + cr.right - w) / 2 + int(j) * (d + dg), dy = cr.bottom - scale(9);
                    c.fill({dx, dy, dx + d, dy + d}, here[j] == shown ? kAccent : draw::rgb(110, 114, 120));
                }
            }
        } else if (hot) {
            kitpaint::drawGlyph(c, cr, UiIcon::Add, kitpaint::kPictureDim);
        }
        std::wstring tip;
        if (!here.empty()) {
            tip = statString(bs[size_t(here[0])].enabledString);
            if (here.size() > 1) tip += L"\n" + std::to_wstring(here.size()) + tr(L" buttons in this place. The game shows the first whose condition holds. Click again for the next one.");
        } else {
            tip = L"Add button here";
        }
        sdlFormDrag(cr,
                    [set, x, y, cell, gap](draw::Point pt) {  // drag: the selected button to the cell under the mouse
                        const uint16_t np = buttonPlaceAt((pt.x - x - gap) / (cell + gap), (pt.y - y - gap) / (cell + gap));
                        if (!np) return;
                        auto bs2 = dataExtras().buttons.set(set);
                        if (!buttonMoveTo(bs2, dataExtras().button, np)) return;
                        dataExtras().buttons.set(set, bs2);
                        gSdlDataForm.invalidate();
                    },
                    [set, here, p] {
                        if (here.empty()) {  // a new button
                            auto bs2 = dataExtras().buttons.set(set);
                            bs2.push_back(buttonNew(uint16_t(p)));
                            const int sel = int(bs2.size()) - 1;
                            return sdlSetButtons(set, std::move(bs2), sel);
                        }
                        dataExtras().button = buttonNextInPlace(here, dataExtras().button);
                        gSdlDataForm.invalidate();
                    },
                    tip, here.empty() ? draw::Cursor::Hand : draw::Cursor::SizeAll,
                    [set] {  // (in its order when it is let go: a drag that comes back changes nothing)
                        auto bs2 = dataExtras().buttons.set(set);
                        dataExtras().button = dataExtras().buttons.arrange(bs2, dataExtras().button);
                        dataExtras().buttons.set(set, std::move(bs2));
                        sdlExtrasChanged();
                    });
        if (!here.empty()) sdlFormMenu([at = sel ? xs.button : here[0]](draw::Point pt) { dataExtras().button = at, sdlButtonMenu(pt); });
    }
    return card.bottom - y;
}

// The Buttons tab's form (the Windows program's paintButtonsForm), from y down.
void sdlPaintButtonsForm(draw::Canvas& c, int& y) {
    DataExtrasModel& x = dataExtras();
    const kitpaint::FormLayout l = sdlFormLayout();
    const int set = std::clamp(dataState().entry, 0, dataExtras().buttons.count() - 1);
    const std::vector<Button> bs = x.buttons.set(set);
    if (x.button >= int(bs.size())) x.button = bs.empty() ? 0 : int(bs.size()) - 1;
    y = sdlx::title(c, l, y, buttonSetName(set), tr(L"Button set ") + std::to_wstring(set) + L"  \x00B7  " + std::to_wstring(bs.size()) + tr(L" buttons"),
                    x.buttons.changed(set), [set] {
                        dataExtras().buttons.reset(set);
                        sdlExtrasChanged();
                    },
                    UiIcon::DatButtons, sdlDataImage(dataTabEntryPicture(buttonsTab(), set)));
    // The card and the tooltip: pictures, in the right column (above the fields when the form is narrow).
    const int cell = scale(64), cardTop = y;
    int picBottom = y + sdlPaintCommandCard(c, set, l.picX, y, cell);
    // Narrow: the fields under the card, and the tooltip at the card's right (the Windows form, wider, has two columns).
    if (!l.twoCol) y = picBottom + scale(16);
    // The buttons, in the order the game checks them: in one place, the first whose condition holds shows.
    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, L"Buttons", x.buttons.changed(set));
    for (size_t i = 0; i < bs.size(); ++i) {
        const Button& b = bs[i];
        const draw::Rect r{l.x0 - scale(6), y, l.colRight, y + l.rowH};
        const bool on = int(i) == x.button, hot = sdlFormHot(r);
        kitpaint::drawListRow(c, r, on, hot);
        int sharing = 0;  // others in the same place
        for (const Button& o : bs) sharing += o.pos == b.pos;
        const int gx = l.x0 + scale(14);  // after the grip
        c.text({gx, y, gx + scale(26), y + l.rowH}, std::to_wstring(i), kDim, draw::kMiddle);
        if (const draw::Image icon = sdlDataImage(dataRefPicture("icons", b.icon)))
            c.fitted(icon, {gx + scale(28), y + scale(3), gx + scale(48), y + l.rowH - scale(3)});
        c.text({gx + scale(54), y, gx + scale(120), y + l.rowH}, buttonCardCell(b.pos), sharing > 1 ? kWarn : kDim, draw::kMiddle);
        c.text({gx + scale(120), y, l.colRight - scale(80), y + l.rowH}, buttonRowTextFrom(b, b.enabledString ? statString(b.enabledString) : L""),
               on ? kAccent : kText, draw::kMiddle | draw::kEllipsis);
        const int bi = int(i);
        sdlFormArea(r,
                    [bi] {
                        dataExtras().button = bi;
                        gSdlDataForm.invalidate();
                    },
                    sharing > 1 ? L"Shares its place with another button: the game shows the first whose condition holds (the higher one in this list)" : L"",
                    true);
        sdlFormMenu([bi](draw::Point at) { dataExtras().button = bi, sdlButtonMenu(at); });
        sdlReorderRow(c, "buttons", r, bi, [set](int from, int to) {
            auto bs2 = dataExtras().buttons.set(set);
            if (const int sel = buttonReorder(bs2, from, to); sel >= 0) sdlSetButtons(set, std::move(bs2), sel);
        });
        // On the row under the mouse: duplicate, earlier, later, remove (ui::rowActions).
        if (hot) {
            auto move = [set, bi](int by) {
                return [set, bi, by] {
                    auto bs2 = dataExtras().buttons.set(set);
                    const int sel = buttonSwapWith(bs2, bi, by);
                    sdlSetButtons(set, std::move(bs2), sel);
                };
            };
            const int w = scale(stardraft::kit::kIconBox), h = std::min(r.height(), scale(stardraft::kit::kIconBox));
            int ax = r.right - scale(4) - w * 4;
            const int ay = (r.top + r.bottom - h) / 2;
            sdlx::iconButton(c, {ax, ay, ax + w, ay + h}, UiIcon::Duplicate, [bi] { sdlButtonDo(ButtonDo::Duplicate, bi); }, tr(L"Duplicate button"));
            ax += w;
            sdlx::iconButton(c, {ax, ay, ax + w, ay + h}, UiIcon::MoveUp, move(-1), L"Move up: checked before the one above", kitpaint::Tone::Normal, buttonCanSwap(dataExtras().buttons, bs, bi, -1));
            ax += w;
            sdlx::iconButton(c, {ax, ay, ax + w, ay + h}, UiIcon::MoveDown, move(1), L"Move down", kitpaint::Tone::Normal, buttonCanSwap(dataExtras().buttons, bs, bi, 1));
            ax += w;
            sdlx::iconButton(c, {ax, ay, ax + w, ay + h}, UiIcon::Close,
                             [bi] { sdlButtonDo(ButtonDo::Remove, bi); }, L"Remove button", kitpaint::Tone::Danger);
        }
        y += l.rowH;
    }
    sdlReorderDropLine(c, "buttons");
    const int added = sdlx::smallButton(c, l.x0, y, l.rowH, L"Add button", [set] {
        auto bs2 = dataExtras().buttons.set(set);
        bs2.push_back(buttonNew(buttonFreePlace(bs2)));
        const int sel = int(bs2.size()) - 1;
        sdlSetButtons(set, std::move(bs2), sel);
    });
    {
        const int x0 = added + scale(8), w = c.measure(tr(L"Copy button from set\x2026")) + scale(20);
        const draw::Rect under{x0, y, x0 + w, y + l.rowH};
        sdlx::smallButton(c, x0, y, l.rowH, tr(L"Copy button from set\x2026"), [under] { sdlButtonFromSet(under); });
    }
    y += l.rowH + scale(8);
    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, bs.empty() ? tr(L"Button") : tr(L"Button ") + std::to_wstring(x.button), x.buttons.changed(set));
    if (!bs.empty()) {  // the tooltip as the game shows it, under the card
        const Button& b = bs[size_t(x.button)];
        if (b.enabledString && b.enabledString <= x.strings.count()) {
            const std::string& raw = x.strings.text(b.enabledString - 1);
            const std::wstring cost = buttonCostText(b, buttonPrefix(raw) ? raw[1] : 0,
                                                     [](const std::string& dat, const std::string& name, int e) { return datValue(dat, name, e, 0); });
            if (l.twoCol) picBottom += scale(12) + paintButtonTooltip(c, {l.picX, picBottom + scale(12), l.picX + 3 * cell + scale(16), 0}, raw, cost);
            else {
                const int tx = l.picX + 3 * cell + scale(16) + scale(16);
                paintButtonTooltip(c, {tx, cardTop, std::min(l.colRight, tx + 3 * cell + scale(16)), 0}, raw, cost);
            }
        }
    }
    if (bs.empty()) {
        sdlx::fieldLabel(c, l, y, L"No buttons", false);
        y += l.rowH;
    } else {
        const int bi = x.button;
        const Button b = bs[size_t(bi)];
        const auto& stock = x.buttons.stock(set);
        const Button* sb = size_t(bi) < stock.size() ? &stock[size_t(bi)] : nullptr;
        if (stock.size() != bs.size()) {  // (buttons came or went: the game's button that does the same)
            const auto same = std::find_if(stock.begin(), stock.end(), [&](const Button& s) { return s.action == b.action && s.actionArg == b.actionArg; });
            sb = same == stock.end() ? nullptr : &*same;
        }
        auto edit = [set, bi](std::function<void(Button&)> f) {
            auto bs2 = dataExtras().buttons.set(set);
            if (size_t(bi) >= bs2.size()) return;
            f(bs2[size_t(bi)]);
            sdlSetButtons(set, std::move(bs2), bi);
        };
        auto row = [&](const wchar_t* name, bool changed, const std::wstring& text, std::function<void(draw::Rect)> click, int number, const std::wstring& tip = L"",
                       draw::Image icon = {}, std::function<void()> open = nullptr) {
            sdlx::fieldLabel(c, l, y, name, changed);
            sdlx::pickBox(c, {l.x0 + l.labelW, y + scale(2), l.x0 + l.labelW + scale(320), y + l.rowH - scale(2)}, text, changed, std::move(click), tip, number,
                          icon, std::move(open));
            y += l.rowH;
        };
        row(L"Position", sb && sb->pos != b.pos, buttonRowColumn(b.pos),
            [edit, b](draw::Rect box) {
                std::vector<ListPickItem> items;
                for (int p = 1; p <= 9; ++p) items.push_back({buttonRowColumn(p), L"", std::to_string(p)});
                std::string picked;
                if (sdlChoose(L"Position", items, std::to_string(b.pos), picked, box)) edit([&](Button& o) { o.pos = uint16_t(std::stoul(picked)); });
            },
            b.pos);
        static const std::string kIcons = "icons";
        const auto& iconNames = DatSchema::entryNames(kIcons);
        row(L"Icon", sb && sb->icon != b.icon, b.icon < iconNames.size() ? widen(iconNames[b.icon]) : dataArtOn() ? tr(L"New icon") : std::wstring(L"Icon"),
            [edit, b](draw::Rect box) {
                std::string picked;
                if (sdlChoose(L"Icon", entryItems("icons"), std::to_string(b.icon), picked, box)) edit([&](Button& o) { o.icon = uint16_t(std::stoul(picked)); });
            },
            b.icon, L"", sdlDataImage(dataRefPicture("icons", b.icon)), dataArtOn() && b.icon < dataIconCount() ? openEntry("icons", b.icon) : nullptr);
        if (dataArtOn()) {  // (a mod: the icon's picture)
            const int x = l.x0 + l.labelW + scale(326 + (b.icon < dataIconCount() ? stardraft::kit::kIconBox : -2)), top = y - l.rowH;
            sdlx::iconButton(c, {x, top + scale(2), x + scale(stardraft::kit::kIconBox), y - scale(2)}, UiIcon::More,
                             [x, y, edit, icon = b.icon] { sdlIconMenu({x, y}, icon, [edit](int n) { edit([n](Button& o) { o.icon = uint16_t(n); }); }); }, tr(L"Icon picture"));
        }
        // Condition and action: their functions, and a value when the function takes one.
        for (int which = 0; which < 2; ++which) {
            const bool cond = which == 0;
            const uint32_t fn = cond ? b.condition : b.action;
            const ButtonFunctionDef* d = cond ? ButtonSets::condition(fn) : ButtonSets::action(fn);
            wchar_t hex[24];
            std::swprintf(hex, 24, L"Function 0x%06X", unsigned(fn));
            row(cond ? L"Shown when" : L"Action", sb && (cond ? sb->condition != fn : sb->action != fn), d ? widen(d->name) : std::wstring(hex),
                [edit, cond, fn](draw::Rect box) {
                    std::vector<ListPickItem> items;
                    for (const auto& f : cond ? ButtonSets::conditions() : ButtonSets::actions()) items.push_back({widen(f.name), L"", std::to_string(f.address)});
                    if (cond && dataState().mod)
                        for (const auto& f : ButtonSets::modConditions()) items.push_back({widen(f.name), L"", std::to_string(f.address)});
                    std::string picked;
                    if (sdlChoose(cond ? L"Shown when" : L"Action", items, std::to_string(fn), picked, box))
                        edit([&](Button& o) { (cond ? o.condition : o.action) = uint32_t(std::stoul(picked)); });
                },
                -1, cond ? L"The game's condition for showing the button" : L"Select the action that the button performs");
            if (d && d->arg) {
                const uint16_t v = cond ? b.conditionArg : b.actionArg;
                const char* kind = buttonArgKind(d->arg);
                row(cond ? L"Shown when: value" : L"Action: value", sb && (cond ? sb->conditionArg != v : sb->actionArg != v), argName(kind, v),
                    [edit, cond, v, kind](draw::Rect box) {
                        std::string picked;
                        if (sdlChoose(L"Value", entryItems(kind), std::to_string(v), picked, box))
                            edit([&](Button& o) { (cond ? o.conditionArg : o.actionArg) = uint16_t(std::stoul(picked)); });
                    },
                    v, L"", sdlDataImage(dataArgPicture(kind, v)), openEntry(kind, v));
            }
        }
        // Texts: the tooltip's first line in the game's colors (a click opens the string in the Strings tab; the arrow
        // picks another string). Under each: a link to the string, and its raw value when "Display raw value" is on.
        sdlx::check(c, {l.x0 + l.labelW, y, l.x0 + l.labelW + scale(300), y + l.rowH}, L"Display raw value", x.rawText,
                    [] {
                        dataExtras().rawText = !dataExtras().rawText;
                        dataExtras().textFor = -1;
                        gSdlDataForm.invalidate();
                    },
                    L"Show each tooltip's string as the game stores it: the hotkey and type characters, and codes as <01>");
        y += l.rowH;
        for (int which = 0; which < 2; ++which) {
            const uint16_t s = which ? b.disabledString : b.enabledString;
            const bool hasString = s >= 1 && s <= x.strings.count();
            const bool strChanged = hasString && x.strings.changed(s - 1);
            sdlx::fieldLabel(c, l, y, which ? L"Tooltip when grayed" : L"Tooltip", (sb && (which ? sb->disabledString != s : sb->enabledString != s)) || strChanged);
            const draw::Rect box{l.x0 + l.labelW, y + scale(2), l.colRight - scale(30), y + l.rowH - scale(2)};
            const bool hot = sdlFormHot(box);
            // (the game's text colors read on a dark ground only)
            kitpaint::drawBox(c, box, kitpaint::kGameTextGround, strChanged ? kGoodLine : hot ? kBorderHot : kBorder);
            const draw::Rect tb{box.left + scale(8), box.top, box.right - scale(8), box.bottom};
            if (hasString) {
                const std::string& raw = x.strings.text(s - 1);
                const size_t nl = raw.find('\n');
                c.pushClip(tb);
                drawGameText(c, {tb.left, tb.top + (tb.height() - scale(18)) / 2, tb.right, tb.bottom}, nl == std::string::npos ? raw : raw.substr(0, nl),
                             draw::rgb(184, 184, 232));
                c.popClip();
                const int sid = s;
                const wchar_t* title = which ? L"Tooltip when grayed" : L"Tooltip";
                if (dataState().mod && !x.strings.mod()) sdlFormArea(box, nullptr, L"", false);  // (the mod's texts did not open)
                else sdlFormArea(box,
                            [sid, box, title] {  // the text in the game text pop-out under the box (its colors, Preview and Raw)
                                const std::string raw = gSdlDataExtras.strings.text(sid - 1);
                                std::string out = tooltipEditText(raw);
                                const draw::Rect under{box.left, box.top, box.right, box.bottom + scale(2)};
                                if (!shellEditGameText(gSdlDataForm, under, title, out)) return;
                                gSdlDataExtras.strings.set(sid - 1, tooltipEditCommit(raw, out));
                                sdlExtrasChanged();
                            },
                            tr(L"Edit the text (string ") + std::to_wstring(s) + tr(L"; every button that uses it changes)"), true);
            } else {
                c.text(tb, L"None", kitpaint::kPictureDim, draw::kMiddle);
            }
            const draw::Rect pick{box.right + scale(6), y + scale(2), l.colRight, y + l.rowH - scale(2)};
            kitpaint::drawGlyph(c, pick, UiIcon::Dropdown, sdlFormHot(pick) ? kAccent : kDim);  // a list: another string
            const std::function<void(draw::Rect)> another = [edit, which, s](draw::Rect box) {
                std::string picked;
                if (sdlChoose(which ? L"Tooltip when grayed" : L"Tooltip", entryItems("strings", true), std::to_string(s), picked, box))
                    edit([&](Button& o) { (which ? o.disabledString : o.enabledString) = uint16_t(std::stoul(picked)); });
            };
            sdlFormArea(pick, [another, box] { another(box); }, L"Another string", true);
            sdlFormStep([another, box](int by, int) { sdlStepPick(another, box, by); });
            y += l.rowH;
            if (hasString) {  // the string: go to it; its raw value
                const int sid = s;
                const int lx = sdlx::link(c, l.x0 + l.labelW, y, scale(22), tr(L"String ") + std::to_wstring(s), [sid] { sdlDataGoTo("strings", sid); },
                                          L"Open in Strings tab");
                if (x.rawText) {
                    const draw::Font of = c.setFont(c.font({draw::Face::Mono}));
                    c.text({lx + scale(12), y, l.colRight, y + scale(22)}, widen(StatTxt::escape(x.strings.text(s - 1))), kDim, draw::kMiddle | draw::kEllipsis);
                    c.setFont(of);
                }
                y += scale(24);
            }
        }
    }
    if (l.twoCol) y = std::max(y, picBottom);
    y += scale(14);
}

#include "sdl_data_scripts.inc"  // a mod's animation scripts, and the Scripts tab

// The Strings, Buttons or Scripts tab (true: it is one of them, painted from y down). The editor shows only on the Strings tab.
bool sdlPaintExtraTab(draw::Canvas& c, int& y) {
    const bool strings = dataState().datTab == stringsTab() && (dataState().project || dataExtras().strings.mod()) && dataExtras().strings.count() > 0;
    if (!strings) {
        sdlStringsCommit();
        sdlDataHide(gSdlStringsText);
        if (dataState().mod && (dataState().datTab == datTabOf("sfxdata") || !modLanguageOf(dataState().mod->folder()).empty())) sdlPaintLanguageRow(c, y);
    }
    if (!extraTab(dataState().datTab) || (!dataState().project && !tabEntries(dataState().datTab))) return false;
    if (strings) sdlPaintStringsForm(c, y);
    else if (dataState().datTab == buttonsTab()) sdlPaintButtonsForm(c, y);
    else if (dataState().datTab == scriptsTab()) sdlPaintScriptsForm(c, y);
    else if (dataState().datTab == iconsTab()) sdlPaintIconsForm(c, y);
    else if (dataState().datTab == wiresTab()) sdlPaintWiresForm(c, y);
    else if (dataState().datTab == interfaceTab()) sdlPaintInterfaceForm(c, y);
    else if (dataState().datTab == colorsTab()) sdlPaintColorsForm(c, y);
    return true;
}

// --- The Units form's Display section and the Players section: the core's paint on the kit faces ----------------------

// The program's side of paintUnitDisplay (core/views_data_display.inc), as data_extras.inc's WinUnitDisplay: the kit
// faces, the list picker, the names and the wireframes' pictures (one bitmap for each of the three). It lives as long
// as the click areas it makes.
struct SdlUnitDisplay final : UnitDisplayHost {
    draw::Canvas* c = nullptr;
    draw::Bitmap wires[3];  // the pictures of this paint, in the order they come (a canvas keeps its copy: a texture)
    int drawn = 0;
    draw::Canvas& canvas() override { return *c; }
    UnitLooks& looks() override { return dataExtras().looks; }
    ButtonSets& buttons() override { return dataExtras().buttons; }
    void edited() override { sdlExtrasChanged(); }
    void tip(draw::Rect r, const std::wstring& tip) override { sdlFormArea(r, nullptr, tip, false); }
    bool choose(const std::wstring& prompt, std::vector<ListPickItem> items, const std::string& current, draw::Rect box, std::string& out) override {
        return sdlChoose(prompt, items, current, out, box);
    }
    std::vector<ListPickItem> entryItems(const char* kind) override { return ::entryItems(kind); }
    std::wstring buttonSetName(int set) override { return ::buttonSetName(set); }
    std::wstring unitName(int unit) override { return entryName("units", unit); }
    bool hasShields(int unit) override { return datValue("units", "Shield Enable", unit) != 0; }
    void pickBox(draw::Rect r, const std::wstring& text, bool changed, std::function<void(draw::Rect)> click, const std::wstring& tip, const char* iconDat,
                 int iconEntry, int number, const char* open) override {
        sdlx::pickBox(*c, r, text, changed, std::move(click), tip, number, iconDat ? sdlDataImage(dataRefPicture(iconDat, uint32_t(iconEntry))) : draw::Image{},
                      openEntry(open, number));
    }
    Wireframes* wireframes(WireKind kind) override { return wireframeSet(kind); }
    void sprite(const Sprite& s, int cx, int cy, float zoom) override {
        if (drawn >= 3 || s.width <= 0 || s.height <= 0) return;
        draw::Bitmap& b = wires[drawn++];
        datapics::spriteToBitmap(s, b);
        const int left = cx - int(s.originX * zoom), top = cy - int(s.originY * zoom);
        const bool whole = zoom == std::floor(zoom);
        c->bitmap(b, {0, 0, s.width, s.height}, {left, top, left + std::max(1, int(s.width * zoom)), top + std::max(1, int(s.height * zoom))}, !whole);
    }
};
SdlUnitDisplay gSdlUnitDisplay;

// A unit's Display section (the core's paint), from y down; the y under it.
int sdlPaintUnitDisplay(draw::Canvas& c, int u, int y) {
    const kitpaint::FormLayout l = sdlFormLayout();
    gSdlUnitDisplay.c = &c, gSdlUnitDisplay.drawn = 0;
    return paintUnitDisplay(gSdlUnitDisplay, RequirementLayout{l.x0, l.labelW, l.rowH, l.colRight}, u, y);
}

// The pictures' copies go before the GPU device does (main_sdl.cpp, with releaseDataPictures).
void sdlDataExtrasRelease() {
    for (draw::Bitmap& b : gSdlUnitDisplay.wires) b = draw::Bitmap();
}

// The program's side of the Players section (core/views_data_players.inc): the form's click areas, the level typed in
// the text prompt, and the change shown (the title, the form).
void sdlFormAreaCursor(draw::Rect r, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor);  // (sdl_data.inc)
struct SdlMapPlayers final : MapPlayersHost {
    bool hot(draw::Rect r) override { return sdlFormHot(r); }
    void area(draw::Rect r, std::function<void()> click, const std::wstring& tip, bool text) override {
        sdlFormAreaCursor(r, std::move(click), tip, text ? draw::Cursor::IBeam : draw::Cursor::Hand);
    }
    bool editNumber(const std::wstring& title, std::string& text, draw::Rect) override {
        std::wstring w = widen(text);
        if (!prompt(title.c_str(), w)) return false;
        text = narrow(w);
        return true;
    }
    void changed() override {
        updateTitle();
        gSdlDataForm.invalidate();
    }
};
SdlMapPlayers gSdlMapPlayers;
