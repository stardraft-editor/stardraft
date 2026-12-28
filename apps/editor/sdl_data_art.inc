// The Graphics section of a mod's Images tab, and the menu of a command icon (the model: core/data_art.inc).

draw::Bitmap gSdlArtPicture;  // the frame that shows

// A sprite sheet for the open image: the dialog, then the import.
const std::vector<std::pair<std::wstring, std::wstring>>& sdlPictureFilters() {
    static const std::vector<std::pair<std::wstring, std::wstring>> f = {{L"PNG, DDS, PCX, BMP, JPG", L"*.png;*.dds;*.pcx;*.bmp;*.jpg;*.jpeg"}};
    return f;
}
void sdlArtFailed(const std::string& error) {
    const std::wstring text = tr(L"Could not change the graphics: ") + trMessage(error);
    shellLogLine(text), setMessage(text);
}
bool sdlSheetDialog(const fs::path& file, const SheetTarget& of, SheetImport& s) {
    stardraft::ArtPicture sheet;
    std::string error;
    if (!dataPictureFile(file, sheet, error)) return sdlArtFailed(error), false;
    s = dataSheetGuess(file, sheet, of);
    if (!gRoot || !runSheetImport(*gRoot, std::move(sheet), of, s)) return false;
    return true;
}
void sdlArtImportSheet(const fs::path& file) {
    const std::shared_ptr<DataArt::Loaded> now = dataArtShown();
    if (!gDataArt.doing.empty()) return;
    if (!now) return void(gDataArt.loaded = [file] { sdlArtImportSheet(file); });
    SheetTarget of;
    of.scale = gDataArt.scale;
    if (stardraft::AnimArt a; now->from != stardraft::ModArt::From::None) {
        of.frames = int(now->file.images[0].frames.size());
        if (stardraft::ArtPicture p; readAnimPicture(now->file, 0, now->boxW, now->boxH, "diffuse", 0, p)) of.cellW = p.width, of.cellH = p.height;
        of.art = [now](int frame, stardraft::ArtPicture& out) { return readAnimPicture(now->file, 0, now->boxW, now->boxH, "diffuse", frame, out); };
    }
    const int unit = dataArtOfUnit() ? dataState().entry : -1, image = dataArtImage();
    if (int w = 0, h = 0; !of.frames) stardraft::ModArt(shellState().data, dataState().mod->folder()).grpBox(datValue("images", "GRP File", image, 0), w, h, &of.frames);
    of.sizes = unit < 0 && image < 999;
    if (unit >= 0) of.shared = dataUnitArtShared(unit), of.shadow = dataShadowOf(image) >= 0 && (of.shared || !dataShadowShared(image, dataShadowOf(image)));
    SheetImport s;
    if (const std::wstring ext = dataLower(file.extension().wstring()); ext == L".grp" || ext == L".anim") {  // (a unit's: the frames are known)
        std::string err;
        s.file = file, s.own = of.shared, s.shadow = of.shadow, s.palette = dataGrpPalette(err);
    } else if (!sdlSheetDialog(file, of, s)) {
        return;
    }
    if (gDataArt.doing.empty() && dataArtImage() == image) s.unit = unit, dataArtImportSheet(std::move(s));
}
void sdlArtImport(const fs::path& file) {
    const std::wstring ext = dataLower(file.extension().wstring());
    if (dataArtOfUnit()) sdlArtImportSheet(file);
    else if (ext == L".grp") dataArtImportGrp(file);
    else if (ext == L".anim") dataArtImportAnim(file);
    else sdlArtImportSheet(file);
}
void sdlIconsImportSheet(const fs::path& file) {
    SheetImport s;
    if (!sdlSheetDialog(file, dataIconsTarget(), s)) return;
    std::string error;
    int first = 0;
    const int n = dataIconsImportSheet(s, first, error);
    if (n < 0) return sdlArtFailed(error);
    if (!n) return setMessage(tr(L"The sprite sheet changes no icon"));
    sdlDataRebuildList();
    if (s.newIcons) dataOpenAdded(first);
    setMessage(tr(L"Imported icons: ") + std::to_wstring(n));
}
// A picture, a .grp or an .anim file dropped on the window: for the open image, or the open icon.
bool sdlIconImportFile(int icon, const fs::path& f, std::function<void(int)> then);
bool sdlArtDrop(const fs::path& f) {
    if (gWorkspace != Workspace::Data || !dataArtOn()) return false;
    const std::wstring ext = dataLower(f.extension().wstring());
    const bool picture = ext == L".png" || ext == L".dds" || ext == L".pcx" || ext == L".bmp" || ext == L".jpg" || ext == L".jpeg";
    if ((dataState().datTab == datTabOf("images") || (dataArtOfUnit() && dataArtImage() >= 0)) && (picture || ext == L".grp" || ext == L".anim")) return sdlArtImport(f), true;
    if (dataState().datTab == iconsTab() && picture) return sdlIconImportFile(dataState().entry, f, nullptr), true;
    return false;
}

fs::path sdlArtFile() {
    ShellFilePick d;
    d.title = shellTr(L"Select graphics"), d.filters = sdlPictureFilters();
    d.filters[0].first += L", GRP, ANIM", d.filters[0].second += L";*.grp;*.anim";
    return shellPickFile(d);
}
void sdlArtPickForUnit() {
    if (const fs::path f = sdlArtFile(); !f.empty()) sdlArtImportSheet(f);
}
int sdlPaintGraphics(draw::Canvas& c, int y, int colRight, int labelW) {
    if (!dataArtOn() || dataArtImage() < 0) return y;
    using From = stardraft::ModArt::From;
    DataArt& a = gDataArt;
    kitpaint::FormLayout l = sdlFormLayout();
    l.labelW = labelW, l.colRight = colRight;  // (the columns of the .dat fields above it)
    const int image = dataArtImage();
    const bool unit = dataArtOfUnit();  // (the pictures of its image, in HD)
    y = kitpaint::drawSectionHeader(c, l.x0, colRight, y, l.rowH, tr(L"Graphics"));
    if (unit) a.scale = 4, a.layer = "diffuse";
    if (image >= 999 && a.scale == 1) a.scale = 2;  // (SD\mainSD.anim has the game's images only)
    const std::shared_ptr<DataArt::Loaded> now = dataArtShown();
    const bool busy = !a.doing.empty();

    // The size.
    if (!unit) sdlx::fieldLabel(c, l, y, tr(L"Size"), now && now->from == From::Mod);
    const int sizes = unit ? 0 : image >= 999 ? 2 : 3, segW = scale(52);
    for (int k = 0; k < sizes; ++k) {
        const int scaleOf = 4 >> k;
        const draw::Rect r{l.x0 + l.labelW + k * segW, y + scale(2), l.x0 + l.labelW + (k + 1) * segW, y + l.rowH - scale(2)};
        const draw::Color ink = kitpaint::drawSegmentFace(c, r, k == 0, k + 1 == sizes, a.scale == scaleOf, sdlFormHot(r));
        c.text(r, dataArtSizeName(scaleOf), ink, draw::kMiddle | draw::kCenter);
        sdlFormArea(r, [scaleOf] { gDataArt.scale = scaleOf, gSdlDataForm.invalidate(); }, L"", true);
    }
    if (unit) {
        const std::wstring name = std::to_wstring(image) + L"  " + datEntryName("images", image);
        sdlx::fieldLabel(c, l, y, tr(L"Image"), now && now->from == From::Mod);
        const draw::Rect r{l.x0 + l.labelW, y, std::min(colRight, l.x0 + l.labelW + c.measure(name)), y + l.rowH};
        c.text(r, name, kAccent, draw::kMiddle | draw::kEllipsis);
        sdlFormArea(r, [image] { sdlDataGoTo("images", image); }, L"", true);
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
        value(tr(L"File"), now->error.empty() ? tr(L"None") : trMessage(now->error), false);
    } else {
        if (!unit) value(tr(L"Source"), now->from != From::Game ? tr(L"Mod") : tr(L"Game"), now->from == From::Mod);
        const int frames = int(now->file.images[0].frames.size());
        if (std::find(now->layers.begin(), now->layers.end(), a.layer) == now->layers.end()) a.layer = now->layers.empty() ? "diffuse" : now->layers[0];
        a.frame = std::clamp(a.frame, 0, std::max(0, frames - 1));
        if (!unit) sdlx::fieldLabel(c, l, y, tr(L"Layer"), false);
        if (!unit) sdlx::pickBox(c, {l.x0 + l.labelW, y + scale(2), std::min(colRight, l.x0 + l.labelW + scale(200)), y + l.rowH - scale(2)}, dataArtLayerName(a.layer), false, [now](draw::Rect box) {
            std::vector<ListPickItem> items;
            for (const std::string& n : now->layers) items.push_back({dataArtLayerName(n), L"", n});
            std::string picked;
            if (sdlChoose(tr(L"Layer"), items, gDataArt.layer, picked, box)) gDataArt.layer = picked, gSdlDataForm.invalidate();
        });
        if (!unit) y += l.rowH;
        sdlx::frameSlider(c, l, y, colRight, "art frame", a.frame, frames);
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
        const auto exportSheet = [] {
            if (const fs::path f = shellPickFolder(shellTr(L"Select export folder")); !f.empty()) dataArtExportSheet(f);
        };
        if (unit) button(tr(L"Import\x2026"), sdlArtPickForUnit, tr(L"Import a sprite sheet, a GRP file or an ANIM file"));
        else button(tr(L"Import"), [x, by, h = l.rowH] {
            kit::MenuItem sheet, png, grp, anim;
            sheet.label = tr(L"Sprite sheet\x2026"), sheet.run = [] {
                ShellFilePick d;
                d.title = shellTr(L"Select sprite sheet"), d.filters = sdlPictureFilters();
                if (const fs::path f = shellPickFile(d); !f.empty()) sdlArtImportSheet(f);
            };
            anim.label = tr(L"ANIM file\x2026"), anim.run = [] {
                ShellFilePick d;
                d.title = shellTr(L"Select ANIM file"), d.filters = {{L"ANIM (*.anim)", L"*.anim"}};
                if (const fs::path f = shellPickFile(d); !f.empty()) dataArtImportAnim(f);
            };
            png.label = tr(L"PNG pictures\x2026"), png.tip = tr(L"Import a folder of pictures, such as diffuse_000.png");
            png.run = [] {
                if (const fs::path f = shellPickFolder(shellTr(L"Select picture folder")); !f.empty()) dataArtImportPictures(f);
            };
            grp.label = tr(L"GRP file\x2026"), grp.run = [] {
                ShellFilePick d;
                d.title = shellTr(L"Select GRP file"), d.filters = {{L"GRP (*.grp)", L"*.grp"}};
                if (const fs::path f = shellPickFile(d); !f.empty()) dataArtImportGrp(f);
            };
            sdlPopupMenu(gSdlDataForm, {x, by + h}, {sheet, png, grp, anim}, L"Graphics");
        }, L"");
        if (unit && now->from != From::None) button(tr(L"Export sheet\x2026"), exportSheet, L"");
        else if (now->from != From::None)
            button(tr(L"Export"), [x, y, h = l.rowH, exportSheet] {
                std::vector<kit::MenuItem> items(3);
                items[0].label = tr(L"Sprite sheet\x2026"), items[0].run = exportSheet;
                items[1].label = tr(L"PNG pictures\x2026"), items[1].tip = tr(L"Export each frame as a PNG picture"), items[1].run = [] {
                    if (const fs::path f = shellPickFolder(shellTr(L"Select export folder")); !f.empty()) dataArtExport(f);
                };
                items[2].label = tr(L"GRP file\x2026"), items[2].run = [] {
                    ShellFilePick d;
                    d.title = shellTr(L"Export GRP file"), d.filters = {{L"GRP (*.grp)", L"*.grp"}}, d.defaultExtension = L"grp", d.fileName = L"image " + std::to_wstring(dataArtImage()), d.save = true;
                    if (const fs::path f = shellPickFile(d); !f.empty()) dataArtExportGrp(f);
                };
                sdlPopupMenu(gSdlDataForm, {x, y + h}, std::move(items), L"Graphics export");
            }, L"");
        if (a.scale != 4 && now->hdMod) button(tr(L"Copy from HD"), [] { dataArtFromHd(); }, tr(L"Resize the HD graphics to this size"));
        if (now->from == From::Mod && !(unit && image >= 999)) button(tr(L"Reset"), [] { dataArtReset(); }, tr(L"Reset to the game graphics"));
        if (now->old) button(tr(L"Previous version"), [] { dataArtPrevious(); }, tr(L"Restore the graphics before the last change"));
        y += l.rowH;
    }
    return y + scale(14);
}
void modFilesWait();  // (core/views_mod_files.inc)
void sdlDataArtRelease() { dataArtWait(), modFilesWait(), gSdlArtPicture = draw::Bitmap(); }

// A command icon in a mod: its picture from a file (`icon` -1: a new icon, whose number `then` gets), to a file, and the game's again.
void sdlIconFailed(const std::string& error) {
    const std::wstring text = tr(L"Could not change the icon: ") + trMessage(error);
    shellLogLine(text), setMessage(text);
}
void sdlIconImport(int icon, std::function<void(int)> then) {
    ShellFilePick d;
    d.title = shellTr(L"Select icon picture"), d.filters = sdlPictureFilters(), d.defaultExtension = L"png";
    if (const fs::path f = shellPickFile(d); !f.empty()) sdlIconImportFile(icon, f, std::move(then));
}
bool sdlIconImportFile(int icon, const fs::path& f, std::function<void(int)> then) {
    std::string error;
    const int n = dataIconImport(icon, f, error);
    if (n < 0) return sdlIconFailed(error), false;
    if (dataState().datTab == iconsTab()) sdlDataRebuildList();
    if (then) then(n);
    return true;
}
void sdlIconExport(int icon) {
    ShellFilePick d;
    d.title = shellTr(L"Export icon"), d.filters = {{L"PNG (*.png)", L"*.png"}}, d.defaultExtension = L"png", d.fileName = L"icon " + std::to_wstring(icon), d.save = true;
    const fs::path f = shellPickFile(d);
    std::string error;
    if (!f.empty() && !dataIconExport(icon, f, error)) sdlIconFailed(error);
}
void sdlIconReset(int icon) {
    if (std::string error; !dataIconReset(icon, error)) sdlIconFailed(error);
    else if (dataState().datTab == iconsTab()) sdlDataRebuildList();
}
bool sdlIconResets(int icon) { return icon < int(DatSchema::entryNames("icons").size()) && dataModIcon(icon); }
// The menu of a button's icon: `take` gets the number of a new one.
void sdlIconMenu(draw::Point at, int icon, std::function<void(int)> take) {
    const bool there = icon >= 0 && icon < dataIconCount();
    std::vector<kit::MenuItem> items(3);
    items[0].label = tr(L"Replace icon\x2026"), items[0].run = [icon] { sdlIconImport(icon, nullptr); };
    if (icon < int(DatSchema::entryNames("icons").size())) items[0].tip = tr(L"Change this icon in all buttons and entries");
    items[1].label = tr(L"New icon\x2026"), items[1].run = [take] { sdlIconImport(-1, take); };
    items[2].label = tr(L"Export icon\x2026"), items[2].run = [icon] { sdlIconExport(icon); };
    if (sdlIconResets(icon)) items.emplace_back(), items[3].label = tr(L"Reset icon"), items[3].run = [icon] { sdlIconReset(icon); };
    items[0].enabled = items[2].enabled = there;
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"Command icons");
}

// The menu of an icon or a wireframe in the grid of all.
struct SdlPictureMenu {
    bool there = true, resets = false;
    std::function<void()> replace, save, reset;
};
void sdlPictureMenu(draw::Point at, int entry, SdlPictureMenu m, const wchar_t* name) {
    std::vector<kit::MenuItem> items;
    const auto add = [&](const std::wstring& label, UiIcon icon, bool on, std::function<void()> run) {
        items.emplace_back();
        items.back().label = label, items.back().icon = int(icon), items.back().enabled = on, items.back().run = std::move(run);
    };
    add(tr(L"Replace\x2026"), UiIcon::Open, m.there, std::move(m.replace));
    add(tr(L"Export\x2026"), UiIcon::Save, m.there, std::move(m.save));
    if (m.resets) add(tr(L"Reset"), UiIcon::Undo, true, std::move(m.reset));
    add(tr(L"Copy number"), UiIcon::Copy, true, [entry] {
        if (draw::Host* h = gSdlDataForm.host()) h->setClipboardText(std::to_string(entry));
    });
    sdlPopupMenu(gSdlDataForm, at, std::move(items), name);
}

// The Icons tab: the open icon large, what can be done with it, and all icons.
void sdlPaintIconsForm(draw::Canvas& c, int& y) {
    const kitpaint::FormLayout l = sdlFormLayout();
    const int count = dataIconCount(), icon = std::clamp(dataState().entry, 0, std::max(0, count - 1));
    const bool added = icon >= int(DatSchema::entryNames("icons").size());
    std::function<void()> reset;
    if (sdlIconResets(icon)) reset = [icon] { sdlIconReset(icon); };
    y = sdlx::title(c, l, y, dataIconName(icon), tr(L"Icon ") + std::to_wstring(icon), reset != nullptr, reset ? reset : [] {}, UiIcon::DatIcons, draw::Image{});
    const auto picture = [&](draw::Rect r, int which) {
        draw::Bitmap* b = paletteBitmap(Mode::Units, which, gState.playerOwner, true);
        if (!b || b->width() <= 0 || b->height() <= 0) return;
        const float k = std::min(float(r.width()) / float(b->width()), float(r.height()) / float(b->height()));
        const int w = std::max(1, int(float(b->width()) * k)), h = std::max(1, int(float(b->height()) * k)), x = (r.left + r.right - w) / 2, top = (r.top + r.bottom - h) / 2;
        c.bitmap(*b, {0, 0, b->width(), b->height()}, {x, top, x + w, top + h}, true);
    };
    const draw::Rect big{l.x0, y, l.x0 + scale(132), y + scale(132)};
    c.fill(big, draw::rgb(20, 21, 24));
    c.roundBox(big, draw::kNone, kBorder, float(scale(3)));
    picture({big.left + scale(10), big.top + scale(10), big.right - scale(10), big.bottom - scale(10)}, icon);
    int x = big.right + scale(16);
    const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) { x = sdlx::smallButton(c, x, y, l.rowH, text, std::move(click), tip) + scale(8); };
    button(tr(L"Replace\x2026"), [icon] { sdlIconImport(icon, nullptr); }, added ? std::wstring() : std::wstring(tr(L"Change this icon in all buttons and entries")));
    button(tr(L"Export\x2026"), [icon] { sdlIconExport(icon); }, L"");
    button(tr(L"New icon\x2026"), [] { sdlIconImport(-1, [](int n) { dataOpenAdded(n); }); }, L"");
    y = big.bottom + scale(20);
    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, tr(L"All icons"), false) + scale(6);
    x = l.x0;
    button(tr(L"Import sheet\x2026"), [] {
        ShellFilePick d;
        d.title = shellTr(L"Select sprite sheet"), d.filters = sdlPictureFilters();
        if (const fs::path f = shellPickFile(d); !f.empty()) sdlIconsImportSheet(f);
    }, L"");
    button(tr(L"Export sheet\x2026"), [] {
        ShellFilePick d;
        d.title = shellTr(L"Export sprite sheet"), d.filters = {{L"PNG (*.png)", L"*.png"}}, d.defaultExtension = L"png", d.fileName = L"command icons", d.save = true;
        std::string error;
        if (const fs::path f = shellPickFile(d); !f.empty() && !dataIconsExportSheet(f, error)) sdlArtFailed(error);
    }, tr(L"Export all icons as one PNG picture"));
    y += l.rowH + scale(10);
    const int cell = scale(44), step = cell + scale(4), across = std::max(1, (l.colRight - l.x0) / step);
    for (int k = 0; k < count; ++k) {
        const int cx = l.x0 + k % across * step, cy = y + k / across * step;
        const draw::Rect r{cx, cy, cx + cell, cy + cell};
        if (r.bottom >= 0 && r.top < gSdlDataForm.height()) {
            c.fill(r, k == icon ? kSel : sdlFormHot(r) ? draw::rgb(36, 39, 44) : draw::rgb(20, 21, 24));
            c.roundBox(r, draw::kNone, k == icon ? kAccent : draw::rgb(44, 47, 52), float(scale(3)));
            picture({r.left + scale(4), r.top + scale(4), r.right - scale(4), r.bottom - scale(4)}, k);
            if (dataIconsChanged().count(k)) kitpaint::drawChangedDot(c, r.right - scale(7), r.top + scale(7));
        }
        sdlFormArea(r, [k] { sdlDataSelect(k); }, dataIconName(k) + L"   #" + std::to_wstring(k), true);
        sdlFormMenu([k](draw::Point at) {
            sdlDataSelect(k);
            sdlPictureMenu(at, k, {true, sdlIconResets(k), [k] { sdlIconImport(k, nullptr); }, [k] { sdlIconExport(k); }, [k] { sdlIconReset(k); }}, L"Command icons");
        });
    }
    y += (count + across - 1) / across * step + scale(14);
}
