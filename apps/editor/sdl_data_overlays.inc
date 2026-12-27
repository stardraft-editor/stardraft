// The Overlay positions section of a mod's Images tab (the model: core/data_overlays.inc): a frame of the image with the points of
// the chosen overlay, which the mouse drags, and their numbers.

namespace overlaysview {

struct State {
    int image = -1, field = 0, point = 0;
    bool all = false;                        // a change goes into every frame
    int typing = -1;                         // point * 2 + (0: x, 1: y)
    int drag = -1, dragX = 0, dragY = 0;     // the point that the mouse drags, and where it is
    draw::Point dragFrom{};                  // where the mouse began
    std::vector<std::pair<draw::Rect, int>> boxes;  // the number boxes of the last paint
};
State g;

uint32_t tblOf(int field) { return uint32_t(std::max(0, datValue("images", dataOverlayFields()[size_t(field)], gSdlDataState.entry, 0))); }
int frameOf(const DataOverlayShown& s) { return std::clamp(gDataArt.frame, 0, std::max(0, int(s.file.frames.size()) - 1)); }
void done(bool ok, const std::string& error) {
    if (!error.empty()) {
        const std::wstring text = tr(L"The positions did not change: ") + widen(error);
        return shellLogLine(text), setMessage(text);
    }
    if (ok) dataSaved();
    gSdlDataForm.invalidate();
}
void move(int point, int x, int y) {
    const DataOverlayShown now = dataOverlayShown(tblOf(g.field));  // (a copy: the change reads it again)
    std::string error;
    done(dataOverlayMove(now, frameOf(now), point, x, y, g.all, error), error);
}
void typeValue(int box) {
    sdlDataCommitEdit();
    const DataOverlayShown& now = dataOverlayShown(tblOf(g.field));
    if (now.file.frames.empty() || box / 2 >= now.file.points) return;
    const auto p = now.file.frames[size_t(frameOf(now))][size_t(box / 2)];
    g.typing = box, g.point = box / 2;
    gSdlDataEntry.setText(std::to_wstring(box % 2 ? p.second : p.first));
    gSdlDataEntry.setVisible(true);
    for (const auto& [r, b] : g.boxes)
        if (b == box) gSdlDataEntry.setFrame({r.left + scale(2), r.top + scale(3), r.right - scale(2), r.bottom - scale(3)});
    gSdlDataEntry.focus(), gSdlDataEntry.select();
    gSdlDataForm.invalidate();
}

}  // namespace overlaysview

bool sdlOverlayTyping() { return overlaysview::g.typing >= 0; }
void sdlOverlayCancel() { overlaysview::g.typing = -1; }
bool sdlOverlayCommit() {
    using namespace overlaysview;
    const int box = std::exchange(g.typing, -1);
    const std::wstring text = gSdlDataEntry.text();
    sdlDataHide(gSdlDataEntry);
    const DataOverlayShown& now = dataOverlayShown(tblOf(g.field));
    if (text.empty() || g.image != gSdlDataState.entry || now.file.frames.empty() || box / 2 >= now.file.points) return true;
    wchar_t* end = nullptr;
    const long v = std::wcstol(text.c_str(), &end, 10);
    if (*end || v < -128 || v > 127) return setMessage(tr(L"Enter a number from -128 to 127")), false;
    const auto p = now.file.frames[size_t(frameOf(now))][size_t(box / 2)];
    move(box / 2, box % 2 ? p.first : int(v), box % 2 ? int(v) : p.second);
    return true;
}
void sdlOverlayTab(int by) {
    using namespace overlaysview;
    int at = -1;
    for (int i = 0; i < int(g.boxes.size()); ++i)
        if (g.boxes[size_t(i)].second == g.typing) at = i + by;
    const int box = at >= 0 && at < int(g.boxes.size()) ? g.boxes[size_t(at)].second : -1;
    if (sdlDataCommitEdit() && box >= 0) typeValue(box);
}

int sdlPaintOverlays(draw::Canvas& c, int y, int colRight, int labelW) {
    using namespace overlaysview;
    g.boxes.clear();
    if (!dataArtOn() || !shellState().ed) return y;
    kitpaint::FormLayout l = sdlFormLayout();
    l.labelW = labelW, l.colRight = colRight;
    const int image = gSdlDataState.entry;
    const auto& fields = dataOverlayFields();
    std::vector<int> has;
    for (int k = 0; k < int(fields.size()); ++k)
        if (tblOf(k)) has.push_back(k);
    if (has.empty()) return y;
    if (g.image != image) g.image = image, g.point = 0, g.drag = g.typing = -1;
    if (!tblOf(g.field)) g.field = has[0], g.point = 0;
    const DataOverlayShown& now = dataOverlayShown(tblOf(g.field));
    y = kitpaint::drawSectionHeader(c, l.x0, colRight, y, l.rowH, tr(L"Overlay positions"));
    sdlx::fieldLabel(c, l, y, tr(L"Overlay"), now.mod);
    sdlx::pickBox(c, {l.x0 + l.labelW, y + scale(2), std::min(colRight, l.x0 + l.labelW + scale(200)), y + l.rowH - scale(2)}, datLabel(fields[size_t(g.field)]), false, [has](draw::Rect box) {
        std::vector<ListPickItem> items;
        for (const int k : has) items.push_back({datLabel(dataOverlayFields()[size_t(k)]), widen(dataOverlayName(tblOf(k))), std::to_string(k)});
        std::string picked;
        if (sdlChoose(tr(L"Overlay"), items, std::to_string(g.field), picked, box)) g.field = std::stoi(picked), g.point = 0, gSdlDataForm.invalidate();
    });
    y += l.rowH;
    sdlx::fieldLabel(c, l, y, tr(L"File"), now.mod);
    const draw::Rect file{l.x0 + l.labelW, y, colRight, y + l.rowH};
    std::wstring what = now.error.empty() ? widen(now.name) : widen(now.error);
    if (now.images > 1) what += L"  \x00B7  " + std::to_wstring(now.images) + tr(L" images");
    c.text(file, what, now.mod ? kGood : kText, draw::kMiddle | draw::kEllipsis);
    if (now.images > 1) sdlFormArea(file, nullptr, tr(L"A change shows on each image with this file"), false);
    y += l.rowH;
    const int frames = int(now.file.frames.size()), frame = frameOf(now);
    if (frames && now.file.points) {
        if (g.point >= now.file.points) g.point = 0;
        sdlx::fieldLabel(c, l, y, tr(L"Frame"), false);
        const int numW = c.measure(L"0000 / 0000"), x0 = l.x0 + l.labelW + scale(8), x1 = std::min(colRight, x0 + scale(260)) - numW - scale(16), cy = y + l.rowH / 2;
        if (x1 - x0 > scale(40)) {
            const draw::Rect track{x0 - scale(8), y, x1 + scale(8), y + l.rowH};
            kitpaint::drawSliderFace(c, x0, x1, cy, frames > 1 ? float(frame) / float(frames - 1) : 0.0f, sdlFormHot(track));
            sdlFormDrag(track, [x0, x1, frames](draw::Point p) {
                sdlDataCommitEdit();
                gDataArt.frame = std::clamp(int(std::lround(double(p.x - x0) * (frames - 1) / std::max(1, x1 - x0))), 0, frames - 1);
                gSdlDataForm.invalidate();
            }, nullptr, L"", draw::Cursor::Hand, [] {});
        }
        c.text({x1 + scale(16), y, x1 + scale(16) + numW, y + l.rowH}, std::to_wstring(frame) + L" / " + std::to_wstring(frames - 1), kDim, draw::kMiddle);
        y += l.rowH;
        sdlx::check(c, {l.x0 + l.labelW, y, colRight, y + l.rowH}, tr(L"Change all frames"), g.all, [] { g.all = !g.all, gSdlDataForm.invalidate(); }, tr(L"The point moves as far in each frame"));
        y += l.rowH + scale(4);

        // The picture: large enough for each point of the file.
        const int side = std::min(colRight - l.x0, scale(260));
        const draw::Rect box{l.x0, y, l.x0 + side, y + side};
        const Grp* grp = dataSprites().grp(image);
        int extent = grp ? std::max({int(grp->width), int(grp->height), 32}) : 64;
        for (const auto& f : now.file.frames)
            for (const auto& p : f)
                if (p != kOverlayOff) extent = std::max({extent, 2 * std::abs(int(p.first)) + 8, 2 * std::abs(int(p.second)) + 8});
        const float zoom = float(side) / float(extent);
        const int cx = box.left + side / 2, my = box.top + side / 2;
        kitpaint::drawBox(c, box, draw::rgb(14, 14, 16), kBorder);
        c.pushClip({box.left + 1, box.top + 1, box.right - 1, box.bottom - 1});
        datapics::drawGameImage(c, image, grp && frame < int(grp->frames.size()) ? frame : 0, false, 0, cx, my, zoom);
        c.line(cx, box.top, cx, box.bottom, draw::rgb(44, 44, 50)), c.line(box.left, my, box.right, my, draw::rgb(44, 44, 50));
        const auto& points = now.file.frames[size_t(frame)];
        const auto at = [&](int k) { return g.drag == k ? std::pair<int, int>{g.dragX, g.dragY} : std::pair<int, int>{points[size_t(k)].first, points[size_t(k)].second}; };
        for (int pass = 0; pass < 2; ++pass)  // (the selected one on top)
            for (int k = 0; k < now.file.points; ++k) {
                if ((k == g.point) != (pass == 1) || points[size_t(k)] == kOverlayOff) continue;
                const auto [px, py] = at(k);
                const int sx = cx + int(std::lround(float(px) * zoom)), sy = my + int(std::lround(float(py) * zoom)), r = scale(5);
                const draw::Color ink = k == g.point ? kAccentBright : draw::rgb(250, 210, 90);
                c.ring({sx - r, sy - r, sx + r + 1, sy + r + 1}, ink, scale(2));
                c.text({sx + r + scale(2), sy - r - scale(12), sx + r + scale(30), sy - r + scale(4)}, std::to_wstring(k + 1), ink, draw::kMiddle);
                const int grab = scale(9);
                sdlFormDrag({std::max(box.left, sx - grab), std::max(box.top, sy - grab), std::min(box.right, sx + grab), std::min(box.bottom, sy + grab)},
                            [k, zoom, was = points[size_t(k)]](draw::Point p) {
                                if (g.typing >= 0) sdlDataCommitEdit();
                                if (g.drag != k) g.drag = g.point = k, g.dragFrom = p;
                                g.dragX = std::clamp(was.first + int(std::lround(float(p.x - g.dragFrom.x) / zoom)), -128, 126);
                                g.dragY = std::clamp(was.second + int(std::lround(float(p.y - g.dragFrom.y) / zoom)), -128, 126);
                                gSdlDataForm.invalidate();
                            },
                            [k] { g.point = k, gSdlDataForm.invalidate(); }, L"", draw::Cursor::SizeAll,
                            [] {
                                if (const int k = std::exchange(g.drag, -1); k >= 0) move(k, g.dragX, g.dragY);
                            });
            }
        c.popClip();

        // The numbers, beside the picture (under it in a narrow form).
        const int tw = scale(230);
        const bool beside = colRight - box.right >= tw + scale(16);
        const int tx = beside ? box.right + scale(16) : l.x0;
        int ty = beside ? y : box.bottom + scale(8);
        const std::vector<kitpaint::Column> cols{{tr(L"Point"), 60}, {L"X", 60}, {L"Y", 60}, {L"", stardraft::kit::kIconBox}};
        kitpaint::drawTableHeader(c, {tx, ty, tx + tw, ty + l.rowH}, cols);
        ty += l.rowH;
        for (int k = 0; k < now.file.points; ++k, ty += l.rowH) {
            const draw::Rect row{tx, ty, tx + tw, ty + l.rowH};
            const bool off = points[size_t(k)] == kOverlayOff;
            const auto [px, py] = at(k);
            if (k == g.point) c.fill(row, kSel);
            sdlFormArea(row, [k] { sdlDataCommitEdit(), g.point = k, gSdlDataForm.invalidate(); }, L"", false);
            c.text({row.left + scale(6), ty, row.left + scale(60), row.bottom}, std::to_wstring(k + 1), kDim, draw::kMiddle);
            for (int axis = 0; axis < 2; ++axis) {
                const draw::Rect r{row.left + scale(60 + 60 * axis), ty, row.left + scale(120 + 60 * axis), row.bottom};
                if (off) {
                    c.text({r.left + scale(6), r.top, r.right, r.bottom}, axis ? L"" : std::wstring(tr(L"Off")), kFaint, draw::kMiddle);
                    continue;
                }
                const bool typed = g.typing == 2 * k + axis;
                if (typed || sdlFormHot(r)) kitpaint::drawFieldBox(c, r, typed ? kitpaint::Field::Focus : kitpaint::Field::Hot);
                if (typed) gSdlDataEntry.setFrame({r.left + scale(2), r.top + scale(3), r.right - scale(2), r.bottom - scale(3)});
                else c.text({r.left + scale(6), r.top, r.right, r.bottom}, std::to_wstring(axis ? py : px), kText, draw::kMiddle);
                g.boxes.push_back({r, 2 * k + axis});
                sdlFormAreaCursor(r, [box = 2 * k + axis] { typeValue(box); }, L"", draw::Cursor::IBeam);
            }
            const int ib = scale(stardraft::kit::kIconBox);
            sdlx::iconButton(c, {row.right - ib, ty + (l.rowH - ib) / 2, row.right, ty + (l.rowH - ib) / 2 + ib}, off ? UiIcon::ShowOff : UiIcon::Show, [k, off] {
                sdlDataCommitEdit(), g.point = k;
                off ? move(k, 0, 0) : move(k, kOverlayOff.first, kOverlayOff.second);
            }, off ? tr(L"Use this point") : tr(L"Do not use this point"));
        }
        y = std::max(box.bottom, ty) + scale(4);
    }
    if (now.mod) {
        sdlx::smallButton(c, l.x0, y, l.rowH, tr(L"Reset"), [name = now.name] {
            sdlDataCommitEdit();
            std::string error;
            done(dataOverlayReset(name, error), error);
        }, tr(L"Reset to the game's positions"));
        y += l.rowH;
    }
    return y + scale(14);
}
// For a snapshot.
std::string sdlOverlaysState() {
    using namespace overlaysview;
    const DataModel& d = dataState();
    if (!d.mod || dataTabName(d.datTab) != "images" || g.image != d.entry || !tblOf(g.field)) return "";
    const DataOverlayShown& now = dataOverlayShown(tblOf(g.field));
    std::string s = "; overlay " + now.name + (now.mod ? " (mod)" : " (game)") + " frame " + std::to_string(frameOf(now)) + " of " + std::to_string(now.file.frames.size()) + ":";
    if (!now.file.frames.empty())
        for (const auto& [x, y] : now.file.frames[size_t(frameOf(now))]) s += " " + std::to_string(x) + "," + std::to_string(y);
    return s;
}
