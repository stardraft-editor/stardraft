// The Graphics section of a mod's Images tab, and the menu of a command icon (the model: core/data_art.inc).

draw::Bitmap gSdlArtPicture;  // the frame that shows

int sdlPaintGraphics(draw::Canvas& c, int y, int colRight, int labelW) {
    if (!dataArtOn()) return y;
    using From = stardraft::ModArt::From;
    DataArt& a = gDataArt;
    kitpaint::FormLayout l = sdlFormLayout();
    l.labelW = labelW, l.colRight = colRight;  // (the columns of the .dat fields above it)
    const int image = gSdlDataState.entry;
    y = kitpaint::drawSectionHeader(c, l.x0, colRight, y, l.rowH, tr(L"Graphics"));
    if (image >= 999 && a.scale == 1) a.scale = 2;  // (SD\mainSD.anim has the game's images only)
    const std::shared_ptr<DataArt::Loaded> now = dataArtShown();
    const bool busy = !a.doing.empty();

    // The size.
    sdlx::fieldLabel(c, l, y, tr(L"Size"), now && now->from == From::Mod);
    const int sizes = image >= 999 ? 2 : 3, segW = scale(52);
    for (int k = 0; k < sizes; ++k) {
        const int scaleOf = 4 >> k;
        const draw::Rect r{l.x0 + l.labelW + k * segW, y + scale(2), l.x0 + l.labelW + (k + 1) * segW, y + l.rowH - scale(2)};
        const draw::Color ink = kitpaint::drawSegmentFace(c, r, k == 0, k + 1 == sizes, a.scale == scaleOf, sdlFormHot(r));
        c.text(r, dataArtSizeName(scaleOf), ink, draw::kMiddle | draw::kCenter);
        sdlFormArea(r, [scaleOf] { gDataArt.scale = scaleOf, gSdlDataForm.invalidate(); }, L"", true);
    }
    y += l.rowH;

    const auto value = [&](const std::wstring& name, const std::wstring& text, bool changed) {
        sdlx::fieldLabel(c, l, y, name, changed);
        c.text({l.x0 + l.labelW, y, colRight, y + l.rowH}, text, changed ? kGood : kText, draw::kMiddle | draw::kEllipsis);
        y += l.rowH;
    };
    const int side = std::min(colRight - l.x0, scale(260));
    if (!now) {
        value(tr(L"File"), busy ? a.doing + L"\x2026" : tr(L"Loading\x2026"), false);
    } else if (now->from == From::None) {
        value(tr(L"File"), now->error.empty() ? tr(L"None") : widen(now->error), false);
    } else {
        value(tr(L"File"), now->from != From::Game ? tr(L"The mod's") : tr(L"The game's"), now->from == From::Mod);
        const int frames = int(now->file.images[0].frames.size());
        if (std::find(now->layers.begin(), now->layers.end(), a.layer) == now->layers.end()) a.layer = now->layers.empty() ? "diffuse" : now->layers[0];
        a.frame = std::clamp(a.frame, 0, std::max(0, frames - 1));
        sdlx::fieldLabel(c, l, y, tr(L"Layer"), false);
        sdlx::pickBox(c, {l.x0 + l.labelW, y + scale(2), std::min(colRight, l.x0 + l.labelW + scale(200)), y + l.rowH - scale(2)}, dataArtLayerName(a.layer), false, [now](draw::Rect box) {
            std::vector<ListPickItem> items;
            for (const std::string& n : now->layers) items.push_back({dataArtLayerName(n), L"", n});
            std::string picked;
            if (sdlChoose(tr(L"Layer"), items, gDataArt.layer, picked, box)) gDataArt.layer = picked, gSdlDataForm.invalidate();
        });
        y += l.rowH;
        // The frame: a slider, with the one before and after at its ends.
        sdlx::fieldLabel(c, l, y, tr(L"Frame"), false);
        const std::wstring at = std::to_wstring(a.frame) + L" / " + std::to_wstring(std::max(0, frames - 1));
        const int numW = c.measure(L"0000 / 0000"), x0 = l.x0 + l.labelW + scale(8), x1 = std::min(colRight, x0 + scale(260)) - numW - scale(16), cy = y + l.rowH / 2;
        if (x1 - x0 > scale(40)) {
            const draw::Rect track{x0 - scale(8), y, x1 + scale(8), y + l.rowH};
            kitpaint::drawSliderFace(c, x0, x1, cy, frames > 1 ? float(a.frame) / float(frames - 1) : 0.0f, sdlFormHot(track));
            sdlFormDrag(track, [x0, x1, frames](draw::Point p) {
                gDataArt.frame = std::clamp(int(std::lround(double(p.x - x0) * (frames - 1) / std::max(1, x1 - x0))), 0, std::max(0, frames - 1));
                gSdlDataForm.invalidate();
            }, nullptr, L"", draw::Cursor::Hand, [] {});
        }
        c.text({x1 + scale(16), y, x1 + scale(16) + numW, y + l.rowH}, at, kDim, draw::kMiddle);
        y += l.rowH + scale(4);
        // The picture, on the checks of a see-through one.
        const draw::Rect box{l.x0, y, l.x0 + side, y + side};
        static std::tuple<std::shared_ptr<DataArt::Loaded>, std::string, int> made;  // (the art itself: a new one can get the address of the old)
        if (const std::tuple<std::shared_ptr<DataArt::Loaded>, std::string, int> want{now, a.layer, a.frame}; made != want) {
            made = want;
            stardraft::ArtPicture p;
            if (!readAnimPicture(now->file, 0, now->boxW, now->boxH, a.layer, a.frame, p) || p.empty()) p = stardraft::ArtPicture::blank(1, 1);
            gSdlArtPicture.resize(p.width, p.height);
            for (size_t i = 0; i < size_t(p.width) * size_t(p.height); ++i) {
                const uint32_t al = p.rgba[i * 4 + 3];
                gSdlArtPicture.pixels()[i] = uint32_t(p.rgba[i * 4] * al / 255) | uint32_t(p.rgba[i * 4 + 1] * al / 255) << 8 | uint32_t(p.rgba[i * 4 + 2] * al / 255) << 16 | al << 24;
            }
            gSdlArtPicture.opaque = false;
            gSdlArtPicture.changed();
        }
        const int cell = scale(10);
        c.pushClip(box);
        for (int by = 0; by * cell < side; ++by)
            for (int bx = 0; bx * cell < side; ++bx)
                c.fill({box.left + bx * cell, box.top + by * cell, box.left + (bx + 1) * cell, box.top + (by + 1) * cell}, (bx + by) & 1 ? draw::rgb(40, 40, 44) : draw::rgb(30, 30, 34));
        const int w = gSdlArtPicture.width(), h = gSdlArtPicture.height();
        const float k = std::min(float(side) / float(std::max(1, w)), float(side) / float(std::max(1, h)));
        const int pw = std::max(1, int(float(w) * k)), ph = std::max(1, int(float(h) * k));
        c.bitmap(gSdlArtPicture, {0, 0, w, h}, {box.left + (side - pw) / 2, box.top + (side - ph) / 2, box.left + (side - pw) / 2 + pw, box.top + (side - ph) / 2 + ph}, true);
        c.popClip();
        c.frame(box, kBorder);
        y = box.bottom;
    }
    y += scale(4);
    if (now && !busy) {  // what can be done with it
        int x = l.x0;
        const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) {
            const int w = c.measure(text) + scale(20);
            if (x > l.x0 && x + w > colRight) x = l.x0, y += l.rowH;
            x = sdlx::smallButton(c, x, y, l.rowH, text, std::move(click), tip) + scale(8);
        };
        const int by = y;
        button(tr(L"Import"), [x, by, h = l.rowH] {
            kit::MenuItem png, grp;
            png.label = tr(L"PNG pictures\x2026"), png.tip = tr(L"A folder with pictures such as diffuse_000.png. The other pictures of the image stay.");
            png.run = [] {
                if (const fs::path f = shellPickFolder(shellTr(L"Select the folder with the pictures")); !f.empty()) dataArtImportPictures(f);
            };
            grp.label = tr(L"GRP file\x2026"), grp.run = [] {
                ShellFilePick d;
                d.title = shellTr(L"Select GRP file"), d.filters = {{L"GRP (*.grp)", L"*.grp"}};
                if (const fs::path f = shellPickFile(d); !f.empty()) dataArtImportGrp(f);
            };
            sdlPopupMenu(gSdlDataForm, {x, by + h}, {png, grp}, L"Graphics");
        }, L"");
        if (now->from != From::None)
            button(tr(L"Export"), [] {
                if (const fs::path f = shellPickFolder(shellTr(L"Select the folder for the pictures")); !f.empty()) dataArtExport(f);
            }, tr(L"Each frame of each layer as a PNG picture, in a new folder"));
        if (a.scale != 4 && now->hdMod) button(tr(L"Copy from HD"), [] { dataArtFromHd(); }, tr(L"The mod's HD graphics in this size"));
        if (now->from == From::Mod) button(tr(L"Reset"), [] { dataArtReset(); }, tr(L"Reset to the game's graphics"));
        if (now->old) button(tr(L"Previous version"), [] { dataArtPrevious(); }, tr(L"The mod's graphics before the last change"));
        y += l.rowH;
    }
    return y + scale(14);
}
void modFilesWait();  // (core/views_mod_files.inc)
void sdlDataArtRelease() { dataArtWait(), modFilesWait(), gSdlArtPicture = draw::Bitmap(); }

// The menu of a command icon in a mod: `take` gets the number of a new one.
void sdlIconMenu(draw::Point at, int icon, std::function<void(int)> take) {
    const auto failed = [](const std::string& error) {
        const std::wstring text = tr(L"The icon did not change: ") + widen(error);
        shellLogLine(text), setMessage(text);
    };
    const auto pick = [](bool save, const std::wstring& name) {
        ShellFilePick d;
        d.title = save ? shellTr(L"Export icon") : shellTr(L"Select the picture of the icon");
        d.filters = {{L"PNG (*.png)", L"*.png"}}, d.defaultExtension = L"png", d.fileName = name, d.save = save;
        return shellPickFile(d);
    };
    const auto import = [failed, pick](int which, std::function<void(int)> then) {
        const fs::path f = pick(false, L"");
        if (f.empty()) return;
        std::string error;
        const int n = dataIconImport(which, f, error);
        if (n < 0) return failed(error);
        if (then) then(n);
    };
    std::vector<kit::MenuItem> items(3);
    items[0].label = tr(L"Replace icon\x2026"), items[0].run = [import, icon] { import(icon, nullptr); };
    items[0].tip = tr(L"Each button and entry with this icon changes");
    items[1].label = tr(L"New icon\x2026"), items[1].run = [import, take] { import(-1, take); };
    items[2].label = tr(L"Export icon\x2026"), items[2].run = [failed, pick, icon] {
        const fs::path f = pick(true, L"icon " + std::to_wstring(icon));
        std::string error;
        if (!f.empty() && !dataIconExport(icon, f, error)) failed(error);
    };
    if (icon >= int(DatSchema::entryNames("icons").size())) items[0].tip.clear();
    else if (dataModIcon(icon)) {
        items.emplace_back();
        items[3].label = tr(L"Reset icon"), items[3].run = [failed, icon] {
            if (std::string error; !dataIconReset(icon, error)) failed(error);
        };
    }
    items[0].enabled = icon >= 0 && icon < dataIconCount(), items[2].enabled = items[0].enabled;
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"Command icons");
}
