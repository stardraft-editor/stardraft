// The Interface and Colors tabs of a mod (the model: core/data_interface.inc).

std::map<std::tuple<int, int, int>, draw::Bitmap> gSdlInterfacePictures;  // (the entry, the frame, the size)
std::map<int, draw::Bitmap> gSdlColorPictures;                            // (the units' and the minimap's color of a player color)
std::map<std::pair<int, int>, draw::Bitmap> gSdlColorUnits;               // (a unit in a palette color)
int gSdlInterfaceOf = -1;

void sdlInterfaceFresh() {
    dataInterfaceLook();
    if (std::exchange(gSdlInterfaceOf, gDataInterface.rev) == gDataInterface.rev) return;
    gSdlInterfacePictures.clear(), gSdlColorPictures.clear();
}
draw::Bitmap* sdlInterfacePicture(int entry, int frame, int size) {
    if (!dataArtOn()) return nullptr;
    sdlInterfaceFresh();
    if (frame < 0) frame = std::max(0, dataInterfaceAt(entry).frame);
    const auto [it, fresh] = gSdlInterfacePictures.try_emplace({entry, frame, size});
    if (fresh)
        if (stardraft::ArtPicture p = dataInterfacePicture(entry, frame, size); !p.empty()) {
            Sprite s;
            s.width = p.width, s.height = p.height, s.rgba = std::move(p.rgba);
            datapics::spriteToBitmap(s, it->second);
        }
    return &it->second;
}
draw::Bitmap* sdlColorPicture(int color) {
    if (!dataArtOn()) return nullptr;
    sdlInterfaceFresh();
    const auto [it, fresh] = gSdlColorPictures.try_emplace(color);
    if (fresh) {
        Sprite s;
        s.width = s.height = 32, s.rgba.assign(32 * 32 * 4, 255);
        const uint32_t rgb = dataColors().rgb(dataColors().unit(color));
        for (size_t i = 0; i < s.rgba.size(); i += 4) s.rgba[i] = uint8_t(rgb >> 16), s.rgba[i + 1] = uint8_t(rgb >> 8), s.rgba[i + 2] = uint8_t(rgb);
        datapics::spriteToBitmap(s, it->second);
    }
    return &it->second;
}

void sdlInterfaceFailed(const std::string& error) {
    if (error.empty()) return;
    const std::wstring text = tr(L"Could not change the mod: ") + trMessage(error);
    shellLogLine(text), setMessage(text);
}
void sdlInterfaceImport(int entry, std::vector<int> frames) {
    ShellFilePick d;
    d.title = shellTr(L"Select picture"), d.filters = {{L"PNG (*.png)", L"*.png"}}, d.defaultExtension = L"png";
    const fs::path f = shellPickFile(d);
    std::string error;
    if (!f.empty() && !dataInterfaceImport(entry, std::move(frames), f, error)) sdlInterfaceFailed(error);
}
void sdlInterfaceExport(int entry, int frame) {
    std::string name = dataInterfaceAt(entry).file;
    name.erase(0, name.find('\\') + 1);
    ShellFilePick d;
    d.title = shellTr(L"Export picture"), d.filters = {{L"PNG (*.png)", L"*.png"}}, d.defaultExtension = L"png", d.save = true;
    d.fileName = widen(name) + L" " + std::to_wstring(frame) + L" " + dataArtSizeName(gDataInterface.scale);
    const fs::path f = shellPickFile(d);
    std::string error;
    if (!f.empty() && !dataInterfaceExport(entry, frame, f, error)) sdlInterfaceFailed(error);
}
void sdlInterfaceReset(int entry, std::vector<int> frames) {
    std::string error;
    if (!dataInterfaceReset({entry}, frames, error)) sdlInterfaceFailed(error);
}
// The frame of the open entry that shows, by its number in the file.
int sdlInterfaceFrame(int entry) {
    const auto& p = dataInterfaceAt(entry);
    return p.frame >= 0 ? p.frame : std::clamp(gDataArt.frame, 0, std::max(0, int(dataInterfaceFrames(entry).size()) - 1));
}
// A PNG picture dropped on the window while the tab shows: the open picture gets it.
bool sdlInterfaceDrop(const fs::path& f) {
    if (gWorkspace != Workspace::Data || !dataArtOn() || dataState().datTab != interfaceTab()) return false;
    std::wstring ext = f.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    if (ext != L".png") return false;
    std::string error;
    if (!dataInterfaceImport(dataState().entry, {sdlInterfaceFrame(dataState().entry)}, f, error)) sdlInterfaceFailed(error);
    return true;
}

// The menu of a picture: `frame` -1: of the whole entry.
void sdlInterfaceMenu(draw::Point at, int entry, int frame) {
    const auto& p = dataInterfaceAt(entry);
    const bool one = frame >= 0 || p.frame >= 0;
    const int shown = frame >= 0 ? frame : std::max(0, p.frame);
    const std::vector<int> frames = one ? std::vector<int>{shown} : std::vector<int>{};
    std::vector<kit::MenuItem> items;
    const auto add = [&](const std::wstring& label, UiIcon icon, std::function<void()> run) {
        items.emplace_back();
        items.back().label = label, items.back().icon = int(icon), items.back().run = std::move(run);
    };
    add(one ? tr(L"Replace\x2026") : tr(L"Replace all frames\x2026"), UiIcon::Open, [entry, frames] { sdlInterfaceImport(entry, frames); });
    add(tr(L"Export\x2026"), UiIcon::Save, [entry, shown] { sdlInterfaceExport(entry, shown); });
    if (one ? dataInterfaceChanged(p.file).count(shown) > 0 : dataInterfaceEntryChanged(entry)) add(tr(L"Reset"), UiIcon::Undo, [entry, frames] { sdlInterfaceReset(entry, frames); });
    add(tr(L"Open in Files"), UiIcon::OpenExternal, [entry] { sdlDataCommitEdit(), sdlModFilesShow(dataInterfaceFileShown(entry)); });
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"Interface");
}

// One picture in its box (a cell of the grid, a frame).
void sdlInterfaceCell(draw::Canvas& c, draw::Rect r, int entry, int frame, bool on, bool changed, int size) {
    c.roundBox(r, on ? kSel : sdlFormHot(r) ? draw::rgb(36, 39, 44) : draw::rgb(20, 21, 24), on ? kAccent : draw::rgb(44, 47, 52), float(scale(3)));
    if (draw::Bitmap* b = sdlInterfacePicture(entry, frame, size)) sdlDrawWire(c, *b, {r.left + scale(5), r.top + scale(5), r.right - scale(5), r.bottom - scale(5)}, b->width() * 2 < r.width() ? r.width() / 2 : 0);
    if (changed) kitpaint::drawChangedDot(c, r.right - scale(7), r.top + scale(7));
}

// The Interface tab: the open cursor or icon with its frames, what can be done with it, and all of them.
void sdlPaintInterfaceForm(draw::Canvas& c, int& y) {
    const kitpaint::FormLayout l = sdlFormLayout();
    const int count = dataInterfaceCount(), entry = std::clamp(dataState().entry, 0, count - 1), cursors = stardraft::interfaceCursors();
    const auto& p = dataInterfaceAt(entry);
    const std::vector<int> frames = dataInterfaceFrames(entry);
    if (gSdlFrame.tab != dataState().datTab || gSdlFrame.entry != entry) gDataArt.frame = 0;  // (another cursor starts at its first frame)
    const int frame = sdlInterfaceFrame(entry);
    const std::set<int> changed = dataInterfaceChanged(p.file);
    if (p.frame < 0) gDataArt.frame = frame;  // (the keys step from the frame that shows)
    sdlFrameCount("interface", int(frames.size()));
    std::function<void()> reset;
    if (dataInterfaceEntryChanged(entry)) reset = [entry] { sdlInterfaceReset(entry, {}); };
    y = sdlx::title(c, l, y, dataInterfaceName(entry), entry < cursors ? tr(L"Cursor") : tr(L"Resource icon"), reset != nullptr, reset ? reset : [] {}, tabIcon(interfaceTab()), draw::Image{});
    sdlx::fieldLabel(c, l, y, tr(L"Size"), false);
    sdlWireSegments(c, l.x0 + l.labelW, y, l.rowH, scale(84), {L"HD", L"HD2", L"SD"}, gDataInterface.scale == 4 ? 0 : gDataInterface.scale == 2 ? 1 : 2, [](int k) { gDataInterface.scale = 4 >> k, gSdlDataForm.invalidate(); });
    y += l.rowH + scale(8);

    const draw::Rect big{l.x0, y, l.x0 + scale(p.frame == 11 ? 300 : 150), y + scale(150)};
    c.roundBox(big, draw::rgb(20, 21, 24), kBorder, float(scale(3)));
    const draw::Rect in{big.left + scale(8), big.top + scale(8), big.right - scale(8), big.bottom - scale(8)};
    if (draw::Bitmap* b = sdlInterfacePicture(entry, frame, gDataInterface.scale); b && b->width() > 0) sdlDrawWire(c, *b, in);
    else c.text(in, tr(L"None"), kDim, draw::kMiddle | draw::kCenter);
    sdlFormArea(big, [] {}, L"", false);
    sdlFormStep([frame, n = int(frames.size())](int by, int) { sdlFrameSet(frame + by, n); });
    sdlFormMenu([entry, frame](draw::Point at) { sdlInterfaceMenu(at, entry, frame); });
    const int right = big.right + scale(16);
    int x = right, ry = y;
    const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) { x = sdlx::smallButton(c, x, ry, l.rowH, text, std::move(click), tip) + scale(8); };
    button(tr(L"Replace\x2026"), [entry, frame] { sdlInterfaceImport(entry, {frame}); }, tr(L"Use a transparent PNG picture"));
    if (frames.size() > 1) button(tr(L"Replace all frames\x2026"), [entry] { sdlInterfaceImport(entry, {}); }, L"");
    button(tr(L"Export\x2026"), [entry, frame] { sdlInterfaceExport(entry, frame); }, L"");
    sdlx::iconButton(c, {x, ry, x + scale(stardraft::kit::kIconBox), ry + l.rowH}, UiIcon::OpenExternal, [entry] { sdlDataCommitEdit(), sdlModFilesShow(dataInterfaceFileShown(entry)); }, tr(L"Open in Files"), kitpaint::Tone::Primary);
    ry += l.rowH + scale(12);
    const int tile = scale(44), tileStep = tile + scale(4), row = std::max(1, (l.colRight - right) / tileStep);
    if (frames.size() > 1)
        for (int k = 0; k < int(frames.size()); ++k) {
            const int cx = right + k % row * tileStep, cy = ry + k / row * tileStep;
            const draw::Rect r{cx, cy, cx + tile, cy + tile};
            sdlInterfaceCell(c, r, entry, k, k == frame, changed.count(k) > 0, gDataInterface.scale);
            sdlFormArea(r, [k, n = int(frames.size())] { sdlFrameSet(k, n); }, tr(L"Frame ") + std::to_wstring(k), true);
            sdlFormMenu([entry, k, n = int(frames.size())](draw::Point at) { sdlFrameSet(k, n), sdlInterfaceMenu(at, entry, k); });
        }
    y = std::max(big.bottom, frames.size() > 1 ? ry + (int(frames.size()) + row - 1) / row * tileStep : 0) + scale(20);

    for (const bool icons : {false, true}) {
        y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, icons ? tr(L"Resource icons") : tr(L"Cursors"), false) + scale(6);
        const int from = icons ? cursors : 0, to = icons ? count : cursors, cell = scale(56), step = cell + scale(4), across = std::max(1, (l.colRight - l.x0) / step);
        for (int k = from; k < to; ++k) {
            const int cx = l.x0 + (k - from) % across * step, cy = y + (k - from) / across * step;
            const draw::Rect r{cx, cy, cx + cell, cy + cell};
            if (r.bottom >= 0 && r.top < gSdlDataForm.height()) sdlInterfaceCell(c, r, k, -1, k == entry, dataInterfaceEntryChanged(k), gDataInterface.scale);
            sdlFormArea(r, [k] { sdlDataSelect(k); }, dataInterfaceName(k), true);
            sdlFormMenu([k](draw::Point at) { sdlDataSelect(k), sdlInterfaceMenu(at, k, -1); });
        }
        y += (to - from + across - 1) / across * step + scale(14);
    }
}

// --- The Colors tab ----------------------------------------------------------------------------------------------------------------

draw::Color sdlColorOf(int number) {
    const uint32_t rgb = dataColors().rgb(number);
    return draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255));
}
// A small window with these palette colors (a number and 0x00RRGGBB): the number of the one clicked, or -1.
int sdlPaletteColorPick(const std::vector<std::pair<int, uint32_t>>& colors, int now, draw::Point at);  // (sdl_mod_files.inc)
void sdlColorPick(int color, bool minimap, draw::Rect box) {
    const auto& now = dataColors();
    if (gMenuShotPick >= 0) {  // (a test's Pick<n>: choice n)
        const int n = std::clamp(std::exchange(gMenuShotPick, -2), 0, int(stardraft::PlayerColors::choices().size()) - 1);
        if (std::string error; !dataColorSet(color, minimap, stardraft::PlayerColors::choices()[size_t(n)], error)) sdlInterfaceFailed(error);
        return;
    }
    std::vector<std::pair<int, uint32_t>> colors;
    for (const uint8_t n : stardraft::PlayerColors::choices()) colors.push_back({n, now.rgb(n)});
    const draw::Point o = gSdlDataForm.origin();
    const int got = sdlPaletteColorPick(colors, minimap ? now.minimap(color) : now.unit(color), {o.x + box.left, o.y + box.bottom + scale(2)});
    std::string error;
    if (got >= 0 && !dataColorSet(color, minimap, got, error)) sdlInterfaceFailed(error);
}
void sdlColorReset(int color) {
    std::string error;
    if (!dataColorReset({color}, error)) sdlInterfaceFailed(error);
}

// A unit in a color, as Remastered colors its art.
draw::Bitmap* sdlColorUnit(int unit, int number) {
    static std::pair<std::wstring, int> kept;
    if (const auto now = dataArtKept(); kept != now) kept = now, gSdlColorUnits.clear();
    const auto [it, fresh] = gSdlColorUnits.try_emplace({unit, number});
    if (!fresh) return &it->second;
    const int image = imageOfUnit(unit);
    bool flip = false;
    if (image < 0) return &it->second;
    const HdFrame& f = hdFrame(image, facingFrame(image, dataSprites().script(image).initFrame, 12, flip));
    if (!f.ok) return &it->second;
    const uint32_t rgb = dataColors().rgb(number);
    const int team[3] = {int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)};
    Sprite s;
    s.width = f.w, s.height = f.h, s.rgba.assign(size_t(f.w) * size_t(f.h) * 4, 0);
    for (int y = 0; y < f.h; ++y)
        for (int x = 0; x < f.w; ++x) {
            const size_t from = (size_t(y) * size_t(f.w) + size_t(x)) * 4, to = (size_t(y) * size_t(f.w) + size_t(flip ? f.w - 1 - x : x)) * 4;
            const float m = f.mask.empty() ? 0 : f.mask[from] / 255.0f;
            for (size_t n = 0; n < 3; ++n) s.rgba[to + n] = uint8_t(float(f.color[from + n]) * (1 + (float(team[n]) / 255.0f - 1) * m));
            s.rgba[to + 3] = f.color[from + 3];
        }
    datapics::spriteToBitmap(s, it->second);
    return &it->second;
}

void sdlColorMenu(draw::Point at, int color, draw::Rect box) {
    std::vector<kit::MenuItem> items(2);
    items[0].label = tr(L"Unit color\x2026"), items[0].run = [color, box] { sdlColorPick(color, false, box); };
    items[1].label = tr(L"Minimap color\x2026"), items[1].run = [color, box] { sdlColorPick(color, true, box); };
    items[1].enabled = dataColors().minimap(color) >= 0;
    if (dataColorResets(color)) items.emplace_back(), items[2].label = tr(L"Reset"), items[2].icon = int(UiIcon::Undo), items[2].run = [color] { sdlColorReset(color); };
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"Colors");
}

// The Colors tab: the open player color on units and on the minimap, and all of them.
void sdlPaintColorsForm(draw::Canvas& c, int& y) {
    const kitpaint::FormLayout l = sdlFormLayout();
    const auto& now = dataColors();
    const int count = now.count(), color = std::clamp(dataState().entry, 0, std::max(0, count - 1));
    std::function<void()> reset;
    if (dataColorResets(color)) reset = [color] { sdlColorReset(color); };
    y = sdlx::title(c, l, y, dataColorName(color), tr(L"Color ") + std::to_wstring(color), reset != nullptr, reset ? reset : [] {}, tabIcon(colorsTab()), draw::Image{});
    for (const bool minimap : {false, true}) {
        const int number = minimap ? now.minimap(color) : now.unit(color);
        if (number < 0) continue;
        const bool changed = minimap ? now.minimapChanged(color) : now.unitChanged(color);
        sdlx::fieldLabel(c, l, y, minimap ? tr(L"Minimap") : tr(L"Units"), changed);
        const draw::Rect box{l.x0 + l.labelW, y + scale(2), l.x0 + l.labelW + scale(96), y + l.rowH - scale(2)};
        c.roundBox(box, sdlColorOf(number), sdlFormHot(box) ? kAccent : changed ? kGood : kBorder, float(scale(3)));
        sdlFormArea(box, [color, minimap, box] { sdlColorPick(color, minimap, box); }, L"", true);
        sdlFormMenu([color, box](draw::Point at) { sdlColorMenu(at, color, box); });
        if (!minimap)  // (the darker shades of it)
            for (int s = 1; s < stardraft::PlayerColors::kShades; ++s) {
                const int sx = box.right + scale(8) + (s - 1) * scale(16);
                c.fill({sx, box.top + scale(3), sx + scale(16), box.bottom - scale(3)}, sdlColorOf(now.unit(color, s)));
            }
        y += l.rowH;
    }
    y += scale(10);
    const int side = scale(112), gap = scale(10);
    static const int kUnits[] = {0, 38, 65, 5};  // (a Marine, a Hydralisk, a Zealot, a Siege Tank)
    int at = 0;
    for (const int unit : kUnits)
        if (draw::Bitmap* b = sdlColorUnit(unit, now.unit(color)); b && b->width() > 0) {
            const draw::Rect r{l.x0 + at * (side + gap), y, l.x0 + at * (side + gap) + side, y + side};
            c.roundBox(r, draw::rgb(20, 21, 24), kBorder, float(scale(3)));
            sdlDrawWire(c, *b, {r.left + scale(8), r.top + scale(8), r.right - scale(8), r.bottom - scale(8)});
            ++at;
        }
    if (at) y += side + scale(20);

    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, tr(L"All colors"), false) + scale(6);
    const int cell = scale(56), step = cell + scale(4), across = std::max(1, (l.colRight - l.x0) / step);
    for (int k = 0; k < count; ++k) {
        const int cx = l.x0 + k % across * step, cy = y + k / across * step;
        const draw::Rect r{cx, cy, cx + cell, cy + cell}, in{r.left + scale(5), r.top + scale(5), r.right - scale(5), r.bottom - scale(5)};
        if (r.bottom >= 0 && r.top < gSdlDataForm.height()) {
            c.roundBox(r, k == color ? kSel : sdlFormHot(r) ? draw::rgb(36, 39, 44) : draw::rgb(20, 21, 24), k == color ? kAccent : draw::rgb(44, 47, 52), float(scale(3)));
            const int mid = in.top + in.height() * 2 / 3;
            c.fill({in.left, in.top, in.right, now.minimap(k) >= 0 ? mid : in.bottom}, sdlColorOf(now.unit(k)));
            if (now.minimap(k) >= 0) c.fill({in.left, mid + scale(2), in.right, in.bottom}, sdlColorOf(now.minimap(k)));
            if (now.changed(k)) kitpaint::drawChangedDot(c, r.right - scale(7), r.top + scale(7));
        }
        sdlFormArea(r, [k] { sdlDataSelect(k); }, dataColorName(k), true);
        sdlFormMenu([k, r](draw::Point p) { sdlDataSelect(k), sdlColorMenu(p, k, r); });
    }
    y += (count + across - 1) / across * step + scale(14);
}

// What the tabs show, for a test: the changed frames of the open picture or the open color, and the mod's files of it.
std::string sdlInterfaceState() {
    const DataModel& d = dataState();
    const stardraft::ModFolderFiles files(shellState().data, d.mod->folder());
    std::vector<std::string> names;
    std::string s = dataTabName(d.datTab) + " " + std::to_string(d.entry) + " \"" + narrow(tabEntryName(d.datTab, d.entry)) + "\": ";
    if (d.datTab == colorsTab()) {
        s += "units " + std::to_string(dataColors().unit(d.entry)) + ", minimap " + std::to_string(dataColors().minimap(d.entry));
        names = {stardraft::PlayerColors::kUnits, stardraft::PlayerColors::kMinimap};
    } else {
        const std::string file = dataInterfaceAt(d.entry).file;
        s += "frame " + std::to_string(sdlInterfaceFrame(d.entry)) + ", changed";
        for (const int f : dataInterfaceChanged(file)) s += " " + std::to_string(f);
        for (const int scale : {4, 2, 1}) names.push_back(stardraft::ModInterface::fileName(file, scale));
    }
    int own = 0;
    for (const std::string& n : names) own += files.has(n);
    return s + "; " + std::to_string(own) + " files; " + std::to_string(tabChangedCount(d.datTab)) + " changed; " + std::to_string(d.history.undo.size()) + " undo steps, " + std::to_string(d.history.redo.size()) + " redo steps";
}

void sdlDataInterfaceRelease() { gSdlInterfacePictures.clear(), gSdlColorPictures.clear(), gSdlColorUnits.clear(); }
