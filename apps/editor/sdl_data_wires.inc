// The Wireframes tab of a mod, and the wireframes in a unit's form (the model: core/data_wires.inc).

std::map<std::tuple<std::wstring, int, int, int>, draw::Bitmap> gSdlWirePictures;  // (the mod and the files' count of changes, the set, the frame, its look)
draw::Bitmap gSdlWireShown[4];  // the open one in its four looks

draw::Bitmap* sdlWirePicture(stardraft::WireKind kind, int frame, bool shields, int size) {
    const Sprite* s = dataWirePicture(kind, frame, shields, size);
    if (!s) return nullptr;
    const auto set = dataWireSet(kind);
    const std::wstring of = set->folder + L"|" + std::to_wstring(set->rev);
    if (!gSdlWirePictures.empty() && std::get<0>(gSdlWirePictures.begin()->first) != of) gSdlWirePictures.clear();
    auto [it, fresh] = gSdlWirePictures.try_emplace({of, int(kind), frame, int(shields) + 2 * size});
    if (fresh) datapics::spriteToBitmap(*s, it->second);
    return &it->second;
}
// A picture in the middle of a box, as large as it fits; `unit` > 0: as if it were a picture of that size (a small one stays small).
void sdlDrawWire(draw::Canvas& c, draw::Bitmap& b, draw::Rect r, int unit = 0) {
    if (b.width() <= 0 || b.height() <= 0) return;
    float k = std::min(float(r.width()) / float(std::max(unit, b.width())), float(r.height()) / float(std::max(unit, b.height())));
    const bool sharp = b.height() <= 64 && k >= 2;  // (SD: whole pixels)
    if (sharp) k = std::floor(k);
    const int w = std::max(1, int(float(b.width()) * k)), h = std::max(1, int(float(b.height()) * k)), x = (r.left + r.right - w) / 2, y = (r.top + r.bottom - h) / 2;
    c.bitmap(b, {0, 0, b.width(), b.height()}, {x, y, x + w, y + h}, !sharp);
}
draw::Rect sdlWireTile(draw::Canvas& c, int x, int y, int side, const std::wstring& caption) {
    const draw::Rect r{x, y, x + side, y + side};
    c.roundBox(r, draw::rgb(0, 0, 0), kBorder, float(scale(3)));  // (the status panel's black, in both themes)
    const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
    c.text({r.left, r.bottom, r.right, r.bottom + scale(18)}, caption, kDim, draw::kMiddle | draw::kCenter | draw::kEllipsis);
    c.setFont(of);
    return r;
}

void sdlWireFailed(const std::string& error) {
    if (error.empty()) return;
    const std::wstring text = tr(L"Could not change the graphics: ") + trMessage(error);
    shellLogLine(text), setMessage(text);
}
void sdlWireImport(int frame) {
    ShellFilePick d;
    d.title = shellTr(L"Select wireframe picture"), d.filters = {{L"PNG (*.png)", L"*.png"}}, d.defaultExtension = L"png";
    const fs::path f = shellPickFile(d);
    std::string error;
    if (!f.empty()) dataWireImport(frame, f, error);
    sdlWireFailed(error);
}
void sdlWireExport(int frame) {
    ShellFilePick d;
    d.title = shellTr(L"Export wireframe"), d.filters = {{L"PNG (*.png)", L"*.png"}}, d.defaultExtension = L"png", d.save = true;
    d.fileName = widen(Wireframes::fileName(gDataWires.kind)) + L" " + std::to_wstring(frame) + L" " + dataArtSizeName(gDataWires.scale);
    if (const fs::path f = shellPickFile(d); !f.empty()) dataWireExport(frame, f);
}
// A PNG picture dropped on the window while the tab shows: the open wireframe gets it.
bool sdlWiresDrop(const fs::path& f) {
    if (gWorkspace != Workspace::Data || !dataArtOn() || dataState().datTab != wiresTab()) return false;
    std::wstring ext = f.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    if (ext != L".png") return false;
    std::string error;
    dataWireImport(dataState().entry, f, error);
    sdlWireFailed(error);
    return true;
}

// A row of segments; the x after it.
void sdlWireSegments(draw::Canvas& c, int x, int y, int rowH, int segW, const std::vector<std::wstring>& names, int on, std::function<void(int)> click) {
    for (int k = 0; k < int(names.size()); ++k) {
        const draw::Rect r{x + k * segW, y + scale(2), x + (k + 1) * segW, y + rowH - scale(2)};
        const draw::Color ink = kitpaint::drawSegmentFace(c, r, k == 0, k + 1 == int(names.size()), k == on, sdlFormHot(r));
        c.text(r, names[size_t(k)], ink, draw::kMiddle | draw::kCenter);
        sdlFormArea(r, [k, click] { click(k); }, L"", true);
    }
}

// The tab: the open wireframe in the colors of its health, what can be done with it, and all wireframes of the set.
void sdlPaintWiresForm(draw::Canvas& c, int& y) {
    using Kind = stardraft::WireKind;
    using From = stardraft::ModArt::From;
    const kitpaint::FormLayout l = sdlFormLayout();
    DataWires& w = gDataWires;
    const int count = dataWireCount(), frame = std::clamp(dataState().entry, 0, std::max(0, count - 1));
    const bool busy = !gDataArt.doing.empty(), changed = dataWiresChanged().count(frame) > 0;
    const auto now = dataWireShown();
    std::function<void()> reset;
    if ((changed || (now && now->from == From::Mod)) && !busy && frame < kDataWireGame[int(w.kind)]) reset = [frame] { dataWireReset(frame); };
    y = sdlx::title(c, l, y, dataWireName(frame), tr(L"Wireframe ") + std::to_wstring(frame), reset != nullptr, reset ? reset : [] {}, UiIcon::DatWireframes, draw::Image{});

    sdlx::fieldLabel(c, l, y, tr(L"Selection"), false);
    sdlWireSegments(c, l.x0 + l.labelW, y, l.rowH, scale(84), {tr(L"Single"), tr(L"Group"), tr(L"Transport")}, int(w.kind), [](int k) { dataWiresShowKind(Kind(k)); });
    y += l.rowH;
    sdlx::fieldLabel(c, l, y, tr(L"Size"), now && now->from == From::Mod);
    sdlWireSegments(c, l.x0 + l.labelW, y, l.rowH, scale(84), {L"HD", L"HD2", L"SD"}, w.scale == 4 ? 0 : w.scale == 2 ? 1 : 2, [](int k) { gDataWires.scale = 4 >> k, gSdlDataForm.invalidate(); });
    y += l.rowH + scale(8);

    // The looks: as the status panel colors the parts at three healths, and the outline with full shields.
    static const wchar_t* looks[4] = {L"Full health", L"Medium health", L"Low health", L"Full shields"};
    const bool drawn = now && now->strip.cells() > 0;
    static std::shared_ptr<DataWires::Shown> made;
    if (made != now) {
        made = now;
        for (int k = 0; k < 4; ++k) {
            stardraft::ArtPicture p = drawn ? wireShown(now->strip, k == 1 ? now->colors.medium : k == 2 ? now->colors.low : now->colors.full, k == 3, now->colors) : stardraft::ArtPicture{};
            Sprite s;
            s.width = p.width, s.height = p.height, s.rgba = std::move(p.rgba);
            if (s.width > 0) datapics::spriteToBitmap(s, gSdlWireShown[k]);
        }
    }
    const int tiles = drawn && !now->strip.outlined() ? 3 : now && !drawn ? 1 : 4, gap = scale(10), side = std::min(scale(150), (l.colRight - l.x0 - 3 * gap) / 4);
    for (int k = 0; k < tiles; ++k) {
        const draw::Rect r = sdlWireTile(c, l.x0 + k * (side + gap), y, side, tr(looks[k]));
        const draw::Rect in{r.left + scale(6), r.top + scale(6), r.right - scale(6), r.bottom - scale(6)};
        if (drawn) sdlDrawWire(c, gSdlWireShown[k], in);
        else if (k == 0) c.text(in, busy ? gDataArt.doing + L"\x2026" : !now ? tr(L"Loading\x2026") : tr(L"None"), kDim, draw::kMiddle | draw::kCenter | draw::kEllipsis);
    }
    if (now && !now->error.empty()) sdlFormArea({l.x0, y, l.x0 + side, y + side}, nullptr, trMessage(now->error), false);
    y += side + scale(26);
    if (!busy) {
        int x = l.x0;
        const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) { x = sdlx::smallButton(c, x, y, l.rowH, text, std::move(click), tip) + scale(8); };
        button(tr(L"Replace\x2026"), [frame] { sdlWireImport(frame); }, tr(L"Use a transparent PNG picture, or an exported one that you changed"));
        if (drawn) button(tr(L"Export\x2026"), [frame] { sdlWireExport(frame); }, tr(L"Export the parts and outlines as one PNG picture"));
        button(tr(L"New wireframe\x2026"), [] { sdlWireImport(-1); }, L"");
    }
    y += l.rowH + scale(20);

    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, tr(L"All wireframes"), false) + scale(6);
    const int cell = scale(64), step = cell + scale(4), across = std::max(1, (l.colRight - l.x0) / step);
    const std::set<int>& own = dataWiresChanged();
    for (int k = 0; k < count; ++k) {
        const int cx = l.x0 + k % across * step, cy = y + k / across * step;
        const draw::Rect r{cx, cy, cx + cell, cy + cell};
        if (r.bottom >= 0 && r.top < gSdlDataForm.height()) {
            c.roundBox(r, k == frame ? kSel : sdlFormHot(r) ? draw::rgb(36, 39, 44) : draw::rgb(0, 0, 0), k == frame ? kAccent : draw::rgb(44, 47, 52), float(scale(3)));
            if (draw::Bitmap* b = sdlWirePicture(w.kind, k, false, w.scale)) sdlDrawWire(c, *b, {r.left + scale(4), r.top + scale(4), r.right - scale(4), r.bottom - scale(4)});
            if (own.count(k)) kitpaint::drawChangedDot(c, r.right - scale(7), r.top + scale(7));
        }
        sdlFormArea(r, [k] { sdlDataSelect(k); }, dataWireName(k) + L"   #" + std::to_wstring(k), true);
        if (!busy)
            sdlFormMenu([k, resets = own.count(k) > 0 && k < kDataWireGame[int(w.kind)]](draw::Point at) {
                sdlDataSelect(k);
                sdlPictureMenu(at, k, {true, resets, [k] { sdlWireImport(k); }, [k] { sdlWireExport(k); }, [k] { dataWireReset(k); }}, L"Wireframes");
            });
    }
    y += (count + across - 1) / across * step + scale(14);
}

// A unit's wireframes in its form: a click opens one in the tab.
int sdlPaintUnitWires(draw::Canvas& c, int unit, int y) {
    if (!dataArtOn() || datReserved("units", unit)) return y;
    const kitpaint::FormLayout l = sdlFormLayout();
    const int frame = dataUnitWire(unit), side = scale(96), gap = scale(10);
    const bool shields = datValue("units", "Shield Enable", unit) != 0;
    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, tr(L"Wireframes"), false) + scale(6);
    for (int k = 0; k < 3; ++k) {
        const auto kind = stardraft::WireKind(k);
        const draw::Rect r = sdlWireTile(c, l.x0 + k * (side + gap), y, side, tr(dataWireKindName(kind).c_str()));
        const draw::Rect in{r.left + scale(5), r.top + scale(5), r.right - scale(5), r.bottom - scale(5)};
        if (draw::Bitmap* b = sdlWirePicture(kind, frame, shields)) {
            // (one scale for the three: a group picture is smaller, as in the game)
            sdlDrawWire(c, *b, in, b->height() > 64 || (!dataWireSet(kind)->sdOnly && dataWireSet(kind)->hd2.count() > frame) ? 128 : 64);
            if (dataWireSet(kind)->changed.count(frame)) kitpaint::drawChangedDot(c, r.right - scale(7), r.top + scale(7));
            if (sdlFormHot(r)) c.roundBox(r, draw::kNone, kAccent, float(scale(3)));
            sdlFormArea(r, [kind, frame] { dataWiresShowKind(kind), dataGoTo("wireframes", frame); }, tr(L"Open in Wireframes"), true);
        } else if (const auto s = dataWireSet(kind); s && frame >= std::max(s->hd2.count(), s->sd.count())) {
            c.text(in, tr(L"None"), kDim, draw::kMiddle | draw::kCenter);
        }
    }
    return y + side + scale(18) + scale(14);
}

void sdlDataWiresRelease() {
    dataWiresWait();
    gSdlWirePictures.clear();
    for (draw::Bitmap& b : gSdlWireShown) b = draw::Bitmap();
}
