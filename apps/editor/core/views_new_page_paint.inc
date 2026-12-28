// The New map page's layout and input (views_new_page.inc has the class, views_new_page_rows.inc the rows and the
// preview): the title, the left column (Start from, Features), the preview with what is under it, the right column (the
// settings; it scrolls), and the bar with Cancel and Create; then the mouse, the wheel and the larger preview.

// The left column: Start from, and for Blank and Noise the Features. Returns the bottom.
int NewPageView::leftColumn(draw::Canvas& c, int x, int y, int right) {
    const int rowH = scale(34), is = scale(16);
    auto row = [&](const genpage::Step& st, UiIcon icon, bool on, const char* group, std::function<void()> click) {
        const draw::Rect r{x, y, right, y + rowH};
        kitpaint::drawListRow(c, r, on, hot(r));
        c.icon({x + scale(10), y + (rowH - is) / 2, x + scale(10) + is, y + (rowH + is) / 2}, int(icon), on ? kAccent : kDim, is);
        c.text({x + scale(36), y, right - scale(6), y + rowH}, tr(st.label), on ? kAccent : kText, draw::kMiddle | draw::kEllipsis);
        hitAdd(r, std::move(click), st.tip);
        hits_.back().name = std::wstring(widen(group)) + L": " + st.label;
        shownChoices.push_back({std::string(group) + " " + narrow(st.label), r});
        y = r.bottom;
    };
    y = kitpaint::drawSectionHeader(c, x, right, y, scale(stardraft::kit::kRowH), L"Start from");
    if (gameMod) {
        static const genpage::Step kFrom[] = {{L"Original game", 0, L"The game's own units, maps and other data"}, {L"Copy a mod", 1, L"All files of a mod that you have"}};
        for (const genpage::Step& st : kFrom) row(st, st.value ? UiIcon::Copy : UiIcon::New, copyMod == (st.value == 1), "Start from", [this, v = st.value == 1] { copyMod = v, invalidate(); });
        return y;
    }
    const int from = source();
    for (size_t k = 0; k < std::size(genpage::kBases); ++k) {
        const genpage::Step& st = genpage::kBases[k];
        const int v = st.value;
        row(st, genpage::kBaseIcons[k], v == from, "Start from", [this, v] { setSource(v); });
    }
    return y;
}

// A mod: its maps as cards, then the card that adds some. Returns the height.
int NewPageView::modMapCards(draw::Canvas& c, int x, int y, int right) {
    const int w = scale(kitpaint::kMapCardW), h = scale(kitpaint::kMapCardH), gap = scale(kitpaint::kMapCardGap), top = y;
    y = kitpaint::drawSectionHeader(c, x, right, y, scale(stardraft::kit::kRowH), L"Maps") + scale(6);
    const int across = std::max(1, (right - x + gap) / (w + gap));
    const auto add = [&](draw::Rect r, std::function<void()> click, const std::wstring& tip, const std::wstring& name, draw::Cursor cursor) {
        r.top = std::max(r.top, bodyTop_), r.bottom = std::min(r.bottom, bodyBottom_);  // (a part that is scrolled away takes no clicks)
        if (r.bottom <= r.top) return;
        hitAdd(r, std::move(click), tip, cursor);
        hits_.back().name = name;
    };
    for (int i = 0; i <= int(modMaps.size()); ++i) {
        const int left = x + i % across * (w + gap), at = y + i / across * (h + gap);
        const draw::Rect r{left, at, left + w, at + h};
        const bool over = hot(r) && host()->mouse(*this).y >= bodyTop_ && host()->mouse(*this).y < bodyBottom_;
        if (i == int(modMaps.size())) {
            kitpaint::drawBox(c, r, over ? kCtlHot : draw::kNone, over ? kBorderHot : kBorder);
            c.icon({r.left, r.top + scale(48), r.right, r.top + scale(80)}, int(UiIcon::Add), over ? kText : kDim, scale(24));
            c.text({r.left, r.top + scale(86), r.right, r.top + scale(110)}, tr(L"Add maps\x2026"), over ? kText : kDim, draw::kCenter | draw::kMiddle);
            add(r, [this] { browseModMaps(); }, L"", L"Add maps", draw::Cursor::Hand);
            continue;
        }
        const fs::path& m = modMaps[size_t(i)];
        const draw::Rect pic = kitpaint::drawMapCard(c, r, host_.mapPicture(m), m.stem().wstring(), host_.mapDetails(m), over, false);
        add(r, nullptr, m.wstring(), m.stem().wstring(), draw::Cursor::Arrow);
        if (over) add(kitpaint::drawCardButton(c, pic, 0, UiIcon::Close, host()->mouse(*this), true), [this, m] { std::erase(modMaps, m), invalidate(); }, tr(L"Remove this map"), L"Remove", draw::Cursor::Hand);
    }
    return y + (int(modMaps.size()) / across + 1) * (h + gap) - top;
}
// A mod's settings: its name and folder, and the mod that it is a copy of.
void NewPageView::modColumn(draw::Canvas& c, int cx, int cr, int top) {
    const size_t firstHit = hits_.size();
    placed_.clear(), placedDrops_.clear();
    mapsStrip_ = {}, mapsMax_ = 0;  // (the row of a map's page)
    for (draw::View* v : std::initializer_list<draw::View*>{&output_, &fromMap_, &tileset_, &terrain_, &format_, &seed_}) placeChild(*v, {}, false);
    const auto browse = [this](stardraft::kit::TextField& f, const wchar_t* title) {
        return [this, &f, title] {
            if (const std::wstring dir = host_.pickFolder(tr(title)); !dir.empty()) setFieldText(f, dir), invalidate();
        };
    };
    int cy = sectionRow(c, cx, cr, top - scroll, L"Mod");
    cy = fieldRow(c, cx, cy, cr, name_, L"Name", nullptr, L"");
    cy = fieldRow(c, cx, cy, cr, location_, L"Location", browse(location_, L"Select folder for mod"), L"The mod goes into a new folder with its name, in this folder");
    if (copyMod) cy = fieldRow(c, cx, cy, cr, fromMod_, L"Mod to copy", browse(fromMod_, L"Select mod folder"), L"");
    else placeChild(fromMod_, {}, false);
    endColumn(cy, top, firstHit);
}
// Blank with no features: the map's tiles (one terrain), at the zoom's size.
void NewPageView::paintFlat(draw::Canvas& c, draw::Rect pv) {
    widgets_.clear(), shownWidgets.clear();
    c.fill(pv, RGB(0, 0, 0));  // (a picture of the game: dark in both themes)
    if (tilesW > 0 && tilesH > 0) {
        const draw::Rect mb = mapBox(tilesW, tilesH);
        // (the picture at the zoom tier's size; the canvas fits it to the box)
        const int pw = pictureSide(std::max(1, int(float(mb.width()) / zoom))), ph = pictureSide(std::max(1, int(float(mb.height()) / zoom)));
        if (flatVersion_ != tilesVersion || flatW_ != pw || flatH_ != ph) {
            newpage::paintTiles(tileset, megaColor_, tileColor_, tiles, tilesW, tilesH, pw, ph, flatPixels_);
            newpage::toBitmap(flatPixels_, pw, ph, flatBitmap_);
            flatVersion_ = tilesVersion, flatW_ = pw, flatH_ = ph;
        }
        c.pushClip(pv);
        c.bitmap(flatBitmap_, {0, 0, pw, ph}, mb, true);
        c.popClip();
    }
    c.roundBox(pv, draw::kNone, kBorder, float(scale(2)));
}

// Copy a map: the map's picture (as the start page's recent maps have it), when the file is a map.
void NewPageView::paintCopy(draw::Canvas& c, draw::Rect pv) {
    widgets_.clear(), shownWidgets.clear();
    c.fill(pv, RGB(0, 0, 0));
    const std::wstring map = fromMapText();
    draw::Bitmap* image = map.empty() ? nullptr : host_.mapPicture(fs::path(map));
    if (image && image->width() > 0 && image->height() > 0) {
        const draw::Rect mb = mapBox(image->width(), image->height());
        c.pushClip(pv);
        c.bitmap(*image, {0, 0, image->width(), image->height()}, mb, true);
        c.popClip();
    } else {
        const int side = scale(48), mx = (pv.left + pv.right) / 2, my = (pv.top + pv.bottom) / 2;
        c.icon({mx - side / 2, my - side / 2, mx + side / 2, my + side / 2}, int(UiIcon::Map), kFaint, side);
    }
    c.roundBox(pv, draw::kNone, kBorder, float(scale(2)));
}

// Under the preview: Back, Forward, New seed and Random settings; the features to add (Melee); the last preview's numbers
// and its problem. Copy a map: the map's details.
void NewPageView::underPreview(draw::Canvas& c, int x0, int right, int ly) {
    const int rowH = scale(stardraft::kit::kFormRowH), bh = scale(stardraft::kit::kButtonH), gapB = scale(stardraft::kit::kButtonGap);
    if (copyMap) {
        const std::wstring map = fromMapText();
        if (!map.empty()) c.text({x0, ly, right, ly + rowH}, host_.mapDetails(fs::path(map)), kDim, draw::kMiddle | draw::kEllipsis);
        return;
    }
    if (!seeded()) return;
    {  // the tries: Back, Forward, New seed; Random settings at the right
        const struct {
            const wchar_t* label;
            const wchar_t* tip;
            std::function<void()> run;
            bool enabled, primary;
            const char* name;
        } bs[2] = {{L"Previous generation", L"The generation before (Alt+Left)", [this] { historyStep(-1); }, historyAt > 0, false, "back"},
                   {L"Next generation", L"The generation after (Alt+Right)", [this] { historyStep(1); }, historyAt + 1 < int(history.size()), false, "forward"}};
        int bx = x0;
        for (const auto& b : bs) {
            const int w = kitpaint::buttonWidth(c, tr(b.label));
            const draw::Rect r{bx, ly, bx + w, ly + bh};
            button(c, r, b.label, b.primary, b.run, b.tip, b.enabled);
            hits_.back().name = b.label;
            shownChoices.push_back({b.name, r});
            bx = r.right + gapB;
        }
        // Randomize map and Randomize settings at the right, each with the shuffle icon.
        const int is = scale(16);
        int rx = right;
        auto shuffle = [&](const wchar_t* label, const wchar_t* tip, std::function<void()> run, const char* name, bool primary) {
            const std::wstring text = tr(label);
            const int w = c.measure(text) + is + scale(30);
            const draw::Rect rr{std::max(bx, rx - w), ly, std::max(bx, rx - w) + w, ly + bh};
            kitpaint::drawButtonFace(c, rr, L"", primary ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, hot(rr) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            const int gx = rr.left + scale(10);
            c.icon({gx, (rr.top + rr.bottom - is) / 2, gx + is, (rr.top + rr.bottom + is) / 2}, int(UiIcon::Shuffle), hot(rr) ? kAccent : kText, is);
            c.text({gx + is + scale(6), rr.top, rr.right, rr.bottom}, text, kText, draw::kMiddle);
            hitAdd(rr, std::move(run), tip);
            hits_.back().name = label;
            shownChoices.push_back({name, rr});
            rx = rr.left - gapB;
            return rr;
        };
        randomRect = shuffle(L"Randomize settings", L"Random settings and a new map. The tileset and map size stay, the pins go.", [this] { randomSettings(); }, "random", false);
        shuffle(L"Randomize map", L"Another map of the same settings; the pins stay (Space)", [this] { generateAgain(); }, "newseed", true);
        ly += bh + scale(8);
    }
    // The numbers of the last preview (in tiles) and the check's problem.
    std::wstring line;
    if (settings.kind == 3) {  // (Remix: the map; the isometric terrain that its tiles gave)
        if (resultFor && result.learnedMaps > 0 && !settings.learnFrom.empty()) {
            line = std::wstring(tr(L"Remix of")) + L" " + settings.learnFrom.front().stem().wstring();
            if (settings.remixIsom && result.remixRebuilt > 0)
                line += L"  \x00B7  " + std::wstring(tr(L"Isometric terrain rebuilt in")) + L" " + std::to_wstring(result.remixRebuilt) + L" " + tr(L"places");
            if (lastRunMs_ > 0) {  // (how long it took, and the tries after the first)
                wchar_t t[64];
                std::swprintf(t, 64, L"%.1f s", lastRunMs_ / 1000);
                line += std::wstring(L"  \x00B7  ") + tr(L"Generated in") + L" " + t;
                if (result.remixTries > 1) line += L", " + std::to_wstring(result.remixTries) + L" " + tr(L"attempts");
            }
        }
        if (userStop_ && !running_) line = tr(L"Stopped. Select Randomize map or change a setting.");
    } else if (settings.kind >= 4) {  // (Noise with no player parts: the bases; Image: the water)
        if (resultFor && settings.kind == 4 && result.bases > 0) line = std::to_wstring(result.bases) + L" " + tr(L"bases");
        if (resultFor && settings.kind == 4 && settings.addBases && result.rushTiles > 0)  // (the bases of the Bases section: the rush distance too)
            line = std::wstring(tr(L"Rush")) + L" " + std::to_wstring(int(std::lround(result.rushTiles))) + L" " + tr(L"tiles") + L"  \x00B7  " + line;
        if (resultFor && settings.kind == 5 && !settings.imageTiles && result.problem.empty())  // (tiles: no water as such)
            line = std::wstring(tr(L"Water")) + L" " + std::to_wstring(int(std::lround(result.water * 100))) + L"%";
    } else if (result.layout.width > 0) {
        line = std::wstring(tr(L"Rush")) + L" " + std::to_wstring(int(std::lround(result.rushTiles))) + L" " + tr(L"tiles") + L"  \x00B7  " +
               (result.naturalTiles > 0 ? std::wstring(tr(L"Natural")) + L" " + std::to_wstring(int(std::lround(result.naturalTiles))) + L" " + tr(L"tiles") + L"  \x00B7  "
                                        : std::wstring()) +
               std::to_wstring(result.bases) + L" " + tr(L"bases") + L"  \x00B7  " + std::to_wstring(result.ramps) + L" " + tr(L"ramps") + L"  \x00B7  " + tr(L"Water") +
               L" " + std::to_wstring(int(std::lround(result.water * 100))) + L"%";
    }
    c.text({x0, ly, right, ly + rowH}, line, kText, draw::kMiddle | draw::kEllipsis);
    ly += rowH;
    std::wstring warn;
    if (settings.kind == 3 && resultFor && result.learnedMaps == 0) warn = tr(settings.learnFrom.empty() ? L"Add a map to remix." : L"Could not read the map. Add another map.");
    else if (settings.kind == 3 && resultFor && !result.ok) warn = tr(L"Some tiles do not fit their neighbors. Select Randomize map.");
    else if (settings.kind == 5 && resultFor && result.problem == "no image") warn = tr(L"Select an image.");
    else if (settings.kind == 5 && resultFor && result.problem == "unreadable image") warn = tr(L"Could not read the image. Select a PNG, BMP, GIF or JPEG image.");
    else if (settings.kind == 4 && settings.addBases && resultFor && !result.ok)
        warn = tr(result.problem.rfind("no room", 0) == 0 ? L"The terrain has no room for all the start locations. Select Randomize map, or set less water and high ground."
                                                          : L"A start location cannot reach the others. Select Randomize map.");
    else if (result.layout.width > 0 && !result.ok) warn = tr(L"The check found a problem in every attempt. Select Randomize map, or move a base, a ramp or a choke.");
    else if (result.tries > 0) warn = tr(L"Seed ") + std::to_wstring(seed) + L", " + tr(L"attempt ") + std::to_wstring(result.tries + 1);
    if (resultFor && !result.featuresLost.empty() && result.ok)
        warn = tr(L"Added high ground was left out: it covers a base, a path or a choke, or no ramp fits. Drag it to open ground.");
    if (!snapMessage.empty()) warn = snapMessage;
    if (!warn.empty()) {
        c.icon({x0, ly + scale(2), x0 + scale(16), ly + scale(18)}, int(UiIcon::Warning), kWarn, scale(16));
        c.text({x0 + scale(22), ly, right, ly + rowH}, warn, kWarn, draw::kMiddle | draw::kEllipsis);
    }
}

// The right column (it scrolls): the shared settings, the source's main settings, the features' settings, and Advanced.
// The end of the settings: what no row placed hides, and the column's height.
void NewPageView::endColumn(int cy, int top, size_t firstHit) {
    for (auto& [i, dd] : layerDrops_) {  // (the layers' dropdowns not shown now: hidden)
        const bool show = placedDrops_.count(i) > 0;
        if (dd->visible() != show) dd->setVisible(show);
    }
    for (auto& [id, box] : boxes_) {  // (the boxes of rows not shown now: hidden)
        const bool show = placed_.count(id) > 0;
        if (!show && box->hasFocus())
            if (draw::Host* h = box->host()) h->focus(*this);
        if (box->visible() != show) box->setVisible(show);
    }
    height_ = cy + scroll - top + scale(8);
    // (the rows' parts over and under the column's place take no clicks)
    for (size_t i = hits_.size(); i-- > firstHit;) {
        draw::Rect& r = hits_[i].r;
        r.top = std::max(r.top, bodyTop_), r.bottom = std::min(r.bottom, bodyBottom_);
        if (r.bottom <= r.top) hits_.erase(hits_.begin() + long(i));
    }
}
int NewPageView::fieldRow(draw::Canvas& c, int cx, int cy, int cr, stardraft::kit::TextField& e, const wchar_t* name, std::function<void()> browse, const wchar_t* tip) {
    const int rowH = scale(stardraft::kit::kFormRowH), bh = scale(stardraft::kit::kButtonH), fieldH = scale(stardraft::kit::kFieldH);
    const int labelW = std::min(scale(160), (cr - cx) * 2 / 5);
    c.text({cx, cy, cx + labelW - scale(8), cy + rowH}, name, kDim, draw::kMiddle | draw::kEllipsis);
    Hit h;
    h.r = {cx, cy, cx + labelW, cy + rowH}, h.name = name, h.tip = tip;
    hits_.push_back(h);
    const std::wstring bt = tr(L"Browse\x2026");
    const int bw = browse ? kitpaint::buttonWidth(c, bt) : 0, fy = cy + (rowH - fieldH) / 2;
    placeChild(e, {cx + labelW, fy, browse ? cr - bw - scale(6) : cr, fy + fieldH}, true);
    if (browse) {
        button(c, {cr - bw, cy + (rowH - bh) / 2, cr, cy + (rowH - bh) / 2 + bh}, bt, false, std::move(browse));
        hits_.back().name = std::wstring(name) + tr(L": Browse");
    }
    return cy + rowH;
}
void NewPageView::rightColumn(draw::Canvas& c, int cx, int cr, int top) {
    const int rowH = scale(stardraft::kit::kFormRowH), bh = scale(stardraft::kit::kButtonH), fieldH = scale(stardraft::kit::kFieldH);
    const int labelW = std::min(scale(160), (cr - cx) * 2 / 5);
    const size_t firstHit = hits_.size();
    int cy = top - scroll;
    MeleeSettings& s = settings;
    placed_.clear(), placedDrops_.clear();
    placeChild(fromMod_, {}, false);
    auto setter = [this](int MeleeSettings::*m) { return [this, m](int v) { settings.*m = v, changed(); }; };
    auto label = [&](const wchar_t* name, const wchar_t* tip = L"") {
        c.text({cx, cy, cx + labelW - scale(8), cy + rowH}, name, kDim, draw::kMiddle | draw::kEllipsis);
        Hit h;
        h.r = {cx, cy, cx + labelW, cy + rowH}, h.name = name, h.tip = tip;
        hits_.push_back(h);
    };
    auto fieldBox = [&](int right) { return draw::Rect{cx + labelW, cy + (rowH - fieldH) / 2, right, cy + (rowH - fieldH) / 2 + fieldH}; };
    // A text field's row, with Browse at its right when `browse` is set.
    auto fieldRow = [&](stardraft::kit::TextField& e, const wchar_t* name, std::function<void()> browse, const wchar_t* tip = L"") {
        cy = this->fieldRow(c, cx, cy, cr, e, name, std::move(browse), tip);
    };
    auto dropRow = [&](NewPageDropdown& d, const wchar_t* name, const wchar_t* tip, draw::Rect* at = nullptr) {
        label(name, tip);
        const draw::Rect r = fieldBox(cr);
        placeChild(d, r, true);
        if (at) *at = r;
        cy += rowH;
    };
    auto doodadsRow = [&] {
        cy = numberRow(c, cx, cy, labelW, cr, "doodads", L"Doodads", s.doodads, 0, 100, 1, nullptr, setter(&MeleeSettings::doodads), L"",
                       L"0 none, 67 about 1 doodad for each 100 tiles (most ladder maps), 100 about 2");
    };
    // A segment of a Symmetry row with the map editor's pictures (stripLook::mirrorIcon: a square and its axes; turns:
    // stripLook::turnDots, a dot for each part), and its name after the picture (empty: the picture alone).
    auto symFace = [&](draw::Rect r, int mask, int dots, const std::wstring& text, bool on) {
        kitpaint::drawButtonFace(c, r, L"", on ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        if (on) c.roundBox(r, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)), std::max(1, scale(2)));
        const int iw = scale(20), tw = text.empty() ? 0 : c.measure(text) + scale(6), x0 = (r.left + r.right - iw - tw) / 2;
        const draw::Rect ir{x0, r.top, x0 + iw, r.bottom};
        const COLORREF col = on ? kAccentBright : hot(r) ? kText : kDim;
        if (dots > 0) stripLook::turnDots(c, ir, dots, col);
        else stripLook::mirrorIcon(c, ir, mask, col, kPanel);
        if (tw) c.text({ir.right + scale(6), r.top, r.right, r.bottom}, text, on ? kAccentBright : kText, draw::kMiddle);
    };
    auto symmetryRows = [&](int value, auto set) {  // (Symmetry: none, the mirrors, a turn of 180°: one row of pictures)
        static const struct {
            int value, mask, dots;
            const wchar_t* name;
            const wchar_t* tip;
        } kSyms[] = {{0, 0, 0, L"None", L"No symmetry"},
                     {1, Mirror::LeftRight, 0, L"Left-right", L"Mirror left and right"},
                     {2, Mirror::TopBottom, 0, L"Top-bottom", L"Mirror top and bottom"},
                     {3, Mirror::LeftRight | Mirror::TopBottom, 0, L"Both", L"Mirror both ways"},
                     {4, 0, 2, L"Turn 180\x00B0", L"The map is turned 180 degrees round its middle"}};
        label(L"Symmetry");
        const int x1 = cx + labelW, w2 = cr - x1, n = 5, by = cy + (rowH - bh) / 2;
        for (int k = 0; k < n; ++k) {
            const draw::Rect r{x1 + w2 * k / n - (k ? 1 : 0), by, x1 + w2 * (k + 1) / n, by + bh};
            symFace(r, kSyms[k].mask, kSyms[k].dots, L"", kSyms[k].value == value);
            const int v = kSyms[k].value;
            hitAdd(r, [set, v] { set(v); }, kSyms[k].tip);
            hits_.back().name = std::wstring(L"Symmetry: ") + kSyms[k].name;
        }
        cy += rowH;
    };
    const bool noise = genpage::wayOf(s.kind, s.blank) == 0, melee = s.kind == 0 && !copyMap;

    // --- The shared settings: an EUD project's name and folder, the tileset, the size, the players, the format.
    cy = sectionRow(c, cx, cr, cy, project ? L"Project and map" : L"Map");
    if (project) {
        fieldRow(name_, L"Name", nullptr);
        fieldRow(location_, L"Location", [this] {
            const std::wstring dir = host_.pickFolder(L"Select folder for project");
            if (!dir.empty()) setLocationText(dir);
        }, L"The project goes into a new folder with its name, in this folder");
        const std::wstring cue = nameText() + L"_EUD.scx";
        if (output_.placeholder() != cue) output_.setPlaceholder(cue);
        fieldRow(output_, L"Output file", [this] {
            const std::wstring file = host_.pickOutputFile(nameText() + L"_EUD.scx");
            if (!file.empty()) setOutputText(file);
        }, L"The map that Build makes");
    } else {
        for (stardraft::kit::TextField* f : {&name_, &location_, &output_}) placeChild(*f, {}, false);
    }
    if (!copyMap && !(s.kind == 3 && !s.learnFrom.empty())) {  // the tileset (Remix and Copy a map: the map's)
        if (tileset_.value() != s.era) tileset_.setValue(s.era);
        dropRow(tileset_, L"Tileset", L"");
    } else {
        placeChild(tileset_, {}, false);
    }
    if (flat()) {  // (Blank: any size, and the terrain)
        const std::span<const uint16_t> sizes = mapSizes();
        cy = numberRow(c, cx, cy, labelW, cr, "w", L"Width", w, 16, maxMapSide(), 1, nullptr, [this](int v) { w = uint16_t(v), changed(); }, L"tiles",
                       L"The map's width: 16 to 256 tiles", sizes);
        cy = numberRow(c, cx, cy, labelW, cr, "h", L"Height", h, 16, maxMapSide(), 1, nullptr, [this](int v) { h = uint16_t(v), changed(); }, L"tiles",
                       L"The map's height: 16 to 256 tiles", sizes);
        const uint16_t id = terrainId();
        const auto at = std::find(terrainIds_.begin(), terrainIds_.end(), id);
        if (at != terrainIds_.end() && terrain_.value() != int(at - terrainIds_.begin())) terrain_.setValue(int(at - terrainIds_.begin()));
        dropRow(terrain_, L"Terrain", L"The terrain on the whole map", &terrainRect);
    } else {
        placeChild(terrain_, {}, false), terrainRect = {};
        if (!copyMap) {  // (the width and the height in one row: the sources with a seed make maps of any two sides)
            const int hl = c.measure(tr(L"Height")) + scale(12), mid = (cx + labelW + cr - hl) / 2;  // (the two sliders as wide as each other)
            numberRow(c, cx, cy, labelW, mid - scale(8), "size", L"Map size", s.size, 64, 256, 16, nullptr, setter(&MeleeSettings::size), L"",
                      L"The map's width in tiles: 128 as most ladder maps");
            cy = numberRow(c, mid + scale(8), cy, hl, cr, "sizeh", L"Height", s.sizeH > 0 ? s.sizeH : s.size, 64, 256, 16, nullptr,
                           [this](int v) { settings.sizeH = v, changed(); }, L"", L"The map's height in tiles");
        }
    }
    if (melee)
        cy = numberRow(c, cx, cy, labelW, cr, "players", L"Players", s.players, 2, 4, 1, nullptr, [this](int v) {
            settings.players = v;
            settings.symmetry = meleeSymmetries(v).front();
            changed();
        }, L"", L"The players of the map: 2 to 4");
    {  // Format: the game that the map is saved for
        const std::vector<int> offered = formatsOffered();
        if (offered != formatItems_) {
            std::vector<stardraft::kit::DropdownItem> items;
            for (int k : offered) items.push_back({formatName(k), -1, -1});
            format_.setItems(std::move(items));
            formatItems_ = offered;
        }
        const auto at = std::find(offered.begin(), offered.end(), format);
        if (at != offered.end() && format_.value() != int(at - offered.begin())) format_.setValue(int(at - offered.begin()));
        dropRow(format_, L"Format", L"The game that the map is saved for", &formatRect);
    }

    // --- The source's main settings.
    if (copyMap) {
        cy = sectionRow(c, cx, cr, cy, L"Copy a map");
        fieldRow(fromMap_, L"Map", [this] { browseCopyMap(); }, L"The new map gets this map's size, tileset, terrain and doodads. The map's file does not change.");
    } else {
        placeChild(fromMap_, {}, false);
    }
    if (!copyMap && s.kind == 3) {  // Remix: the map to remix (the first that the user adds)
        cy = sectionRow(c, cx, cr, cy, L"Remix");
        if (s.learnFrom.empty()) mapsStrip_ = {};
        else cy = mapCards(c, cx, cy, cr) + scale(8);
        const bool reference = !s.learnFrom.empty();  // (after the map to remix: reference maps)
        const std::wstring at = tr(reference ? L"Add reference map\x2026" : L"Add map\x2026");
        const draw::Rect ar = kitpaint::smallButtonRect(c, cx, cy, rowH, at);
        kitpaint::drawButtonFace(c, ar, at, kitpaint::Tone::Normal, hot(ar) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hitAdd(ar, [this] { addLearnMap(); },
               reference ? L"Select a map of the same tileset. With Map's tiles, its tile neighbors are allowed too."
                         : L"Select the map to remix. Its tileset is the tileset of the new map.");
        hits_.back().name = L"Add map";
        shownChoices.push_back({"addmap", ar});
        cy += rowH;
        cy = stepsRow(c, cx, cy, labelW, cr, L"Tiles", genpage::kRemixTerrain, s.remixIsom ? 0 : 1, [this](int v) { settings.remixIsom = v == 0, changed(); });
        if (s.remixIsom) symmetryRows(s.remixSymmetry, [this](int v) { settings.remixSymmetry = v, changed(); });
        else
            cy = stepsRow(c, cx, cy, labelW, cr, L"Layout", genpage::kRemixLayouts, s.remixKeepLayout ? 1 : 0,
                          [this](int v) { settings.remixKeepLayout = v == 1, changed(); });
    } else {
        mapsStrip_ = {}, mapsMax_ = 0;
    }
    if (!copyMap && s.kind == 5) {  // Image: the image and how it is read
        cy = sectionRow(c, cx, cr, cy, L"Image");
        if (!s.image.empty()) cy = imageCard(c, cx, cy, cr) + scale(8);
        const std::wstring ct = tr(L"Select image\x2026");
        const draw::Rect ir = kitpaint::smallButtonRect(c, cx, cy, rowH, ct);
        kitpaint::drawButtonFace(c, ir, ct, kitpaint::Tone::Normal, hot(ir) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hitAdd(ir, [this] { chooseImage(); }, L"A PNG, BMP, GIF or JPEG image: a drawing, a photo or a height map");
        hits_.back().name = L"Select image";
        shownChoices.push_back({"selectimage", ir});
        cy += rowH;
        if (!s.image.empty()) {  // (the image's choices: once there is an image)
            cy = stepsRow(c, cx, cy, labelW, cr, L"Fit", genpage::kImageFit, s.imageCrop ? 1 : 0, [this](int v) { settings.imageCrop = v == 1, changed(); });
            cy = stepsRow(c, cx, cy, labelW, cr, L"Make as", genpage::kImageMake, s.imageTiles ? 1 : 0, [this](int v) { settings.imageTiles = v == 1, changed(); });
            if (s.imageTiles) {
                cy = stepsRow(c, cx, cy, labelW, cr, L"Match", genpage::kImageMatch, s.imageMatchLight ? 1 : 0,
                              [this](int v) { settings.imageMatchLight = v == 1, changed(); });
                // (the image's colors before the match: other tiles for the same image)
                cy = numberRow(c, cx, cy, labelW, cr, "ihue", L"Hue", s.imageHue, -180, 180, 1, nullptr, [this](int v) { settings.imageHue = v, changed(); },
                               L"\x00B0", L"Turns the image's colors round the color wheel before the tiles are matched (0: as the image is)");
                cy = numberRow(c, cx, cy, labelW, cr, "isat", L"Saturation", s.imageSaturation, 0, 200, 1, nullptr,
                               [this](int v) { settings.imageSaturation = v, changed(); }, L"%", L"100: the colors of the image; 0: gray; more than 100: stronger colors");
                cy = numberRow(c, cx, cy, labelW, cr, "ibright", L"Brightness", s.imageBrightness, -50, 50, 1, nullptr,
                               [this](int v) { settings.imageBrightness = v, changed(); }, L"", L"Less than 0: darker tiles; more than 0: lighter tiles");
                cy = numberRow(c, cx, cy, labelW, cr, "icontrast", L"Contrast", s.imageContrast, 0, 100, 1, nullptr,
                               [this](int v) { settings.imageContrast = v, changed(); }, L"", L"More than 50: the light and the dark parts are further apart");
            } else
                cy = stepsRow(c, cx, cy, labelW, cr, L"Read as", genpage::kImageRead, s.imageColors ? 1 : 0,
                              [this](int v) { settings.imageColors = v == 1, changed(); });
            if (!s.imageTiles && s.imageColors)  // the colors: the way to read them
                cy = stepsRow(c, cx, cy, labelW, cr, L"Colors as", genpage::kImageRules, s.imageColorRule, [this](int v) { settings.imageColorRule = v, changed(); });
            if (!s.imageTiles && s.imageColors && s.imageColorRule == 4)  // (which color group is water, ground and high ground)
                cy = numberRow(c, cx, cy, labelW, cr, "iorder", L"Color order", s.imageColorOrder + 1, 1, 6, 1, nullptr,
                               [this](int v) { settings.imageColorOrder = v - 1, changed(); }, L"",
                               L"Which of the dark, middle and light colors are water, ground and high ground: 6 orders");
            if (!s.imageTiles && !s.imageColors) {  // light and dark: the contrast, then where the water and the high ground start
                cy = numberRow(c, cx, cy, labelW, cr, "icontrast", L"Contrast", s.imageContrast, 0, 100, 1, nullptr,
                               [this](int v) { settings.imageContrast = v, changed(); }, L"",
                               L"More than 50: the light and the dark parts are further apart (more water and high ground)");
                cy = numberRow(c, cx, cy, labelW, cr, "iwater", L"Water below", s.imageWater, 0, 100, 1, nullptr,
                               [this](int v) { settings.imageWater = v, settings.imageHigh = std::max(settings.imageHigh, v), changed(); }, L"%",
                               L"Parts darker than this are water (0: no water)");
                cy = numberRow(c, cx, cy, labelW, cr, "ihigh", L"High ground above", s.imageHigh, 0, 100, 1, nullptr,
                               [this](int v) { settings.imageHigh = v, settings.imageWater = std::min(settings.imageWater, v), changed(); }, L"%",
                               L"Parts lighter than this are high ground (100: no high ground)");
                cy = checkRow(c, cx, cy, labelW, cr, L"Invert", s.imageInvert, [this](bool v) { settings.imageInvert = v, changed(); },
                              L"On: dark parts are high ground and light parts are water");
            }
            if (imageClear_)
                cy = stepsRow(c, cx, cy, labelW, cr, L"Transparent", genpage::kImageClear, s.imageNullClear ? 1 : 0,
                              [this](int v) { settings.imageNullClear = v == 1, changed(); });
        }
    }
    if (melee) {  // Melee: the bases, then the terrain round them
        cy = sectionRow(c, cx, cr, cy, L"Bases");
        {  // the symmetry: the choices for the players
            const std::vector<MeleeSymmetry> syms = meleeSymmetries(s.players);
            label(L"Symmetry");
            const int x1 = cx + labelW, w2 = cr - x1, n = int(syms.size()), by = cy + (rowH - bh) / 2;
            for (int k = 0; k < n; ++k) {  // (joined segments)
                const draw::Rect r{x1 + w2 * k / n - (k ? 1 : 0), by, x1 + w2 * (k + 1) / n, by + bh};
                const bool on = syms[size_t(k)] == s.symmetry;
                const std::wstring text = syms[size_t(k)] == MeleeSymmetry::Rotate180         ? L"Turn 180\x00B0"
                                          : syms[size_t(k)] == MeleeSymmetry::MirrorBoth      ? L"Mirror both"
                                          : syms[size_t(k)] == MeleeSymmetry::MirrorLeftRight ? L"Left-right"
                                          : syms[size_t(k)] == MeleeSymmetry::MirrorTopBottom ? L"Top-bottom"
                                                                                              : L"Turn";
                const MeleeSymmetry sym = syms[size_t(k)];
                symFace(r,
                        sym == MeleeSymmetry::MirrorBoth        ? Mirror::LeftRight | Mirror::TopBottom
                        : sym == MeleeSymmetry::MirrorLeftRight ? int(Mirror::LeftRight)
                        : sym == MeleeSymmetry::MirrorTopBottom ? int(Mirror::TopBottom)
                                                                : 0,
                        sym == MeleeSymmetry::Rotate180 ? 2 : sym == MeleeSymmetry::Turn ? s.players : 0, tr(text.c_str()), on);
                hitAdd(r, [this, sym] { settings.symmetry = sym, changed(); },
                       sym == MeleeSymmetry::Turn              ? L"The players' parts are turned round the middle (the terrain is not exactly the same)"
                       : sym == MeleeSymmetry::MirrorLeftRight ? L"Mirror left and right: each player's part is the same, exactly"
                       : sym == MeleeSymmetry::MirrorTopBottom ? L"Mirror top and bottom: each player's part is the same, exactly"
                                                               : L"Each player's part is the same, exactly");
                hits_.back().name = tr(L"Symmetry: ") + text;
            }
            cy += rowH;
        }
        cy = numberRow(c, cx, cy, labelW, cr, "bases", L"Bases per player", s.basesPerPlayer, 2, 8, 1, nullptr, setter(&MeleeSettings::basesPerPlayer), L"",
                       L"Includes the main and the natural. Most ladder maps: 4 or 5.");
        cy = numberRow(c, cx, cy, labelW, cr, "rush", L"Rush distance", s.rush, 0, 100, 1,
                       [this](int v) { return meleeRushTarget(settings.players, v) * settings.size / 128; }, setter(&MeleeSettings::rush), L"tiles",
                       L"Start to start by ground, close positions");
        cy = sectionRow(c, cx, cr, cy, L"Terrain");
        cy = numberRow(c, cx, cy, labelW, cr, "height", L"High ground", s.height, 0, 100, 1, [](int v) { return int(std::lround(meleeHighShare(v) * 100)); },
                       setter(&MeleeSettings::height), L"%", L"Share of walkable ground that is high ground. Most ladder maps: 42%.");
        cy = numberRow(c, cx, cy, labelW, cr, "water", L"Water", s.water, 0, 25, 1, nullptr, setter(&MeleeSettings::water), L"%", L"The share of the map that is water");
        cy = numberRow(c, cx, cy, labelW, cr, "open", L"Openness", s.openness, 0, 100, 1, nullptr, setter(&MeleeSettings::openness), L"",
                       L"Path width: 6 tiles at 0, 8 at 50 (most ladder maps), 10 at 100");
        doodadsRow();
        if (!s.blank) cy = layerRows(c, cx, cy, labelW, cr);  // (Noise: the fields add the patches; the features put the water and the high ground)
    }
    if (!copyMap && noise && s.kind == 4 && !s.blank) {  // Noise with no player parts: the layers, the symmetry, the bases round the map
        cy = layerRows(c, cx, cy, labelW, cr);
        cy = sectionRow(c, cx, cr, cy, L"Layout");
        symmetryRows(s.shapeSymmetry, [this](int v) { settings.shapeSymmetry = v, settings.addBases = settings.addBases && v != 0, changed(); });  // (None: no bases, TER-123)
        doodadsRow();
    }

    // --- Bases (closed and off by default, TER-123): start locations and bases on the terrain of Blank and Noise.
    if (!copyMap && s.kind == 4) {
        cy += scale(8);
        const draw::Rect hr{cx, cy, cr, cy + rowH};
        c.icon({cx, cy + (rowH - scale(16)) / 2, cx + scale(16), cy + (rowH + scale(16)) / 2}, int(basesOpen ? UiIcon::ChevronDown : UiIcon::ChevronRight), kText, scale(16));
        c.text({cx + scale(22), cy, cr, cy + rowH}, L"Bases", hot(hr) ? kAccent : kText, draw::kMiddle);
        hitAdd(hr, [this] { basesOpen = !basesOpen, invalidate(); }, basesOpen ? L"Hide the bases' settings" : L"Show the bases' settings");
        hits_.back().name = L"Bases";
        shownChoices.push_back({"bases section", hr});
        cy += rowH;
        if (basesOpen) {
            cy = checkRow(c, cx, cy, labelW, cr, L"Add bases", s.addBases, [this](bool v) {
                const bool wasFlat = flat();
                settings.addBases = v;
                if (v && settings.shapeSymmetry == 0) settings.shapeSymmetry = settings.players == 2 ? 1 : 3;  // (the bases need a symmetry: equal for each player)
                if (wasFlat && !flat()) sizeFromFlat();  // (the size goes with it)
                newTries();
            }, L"Start locations and bases with minerals and geysers, on open ground of the terrain");
            if (s.addBases) {
                if (s.blank)  // (Noise has the row in Layout)
                    symmetryRows(s.shapeSymmetry, [this](int v) { settings.shapeSymmetry = v, settings.addBases = v != 0, changed(); });
                cy = numberRow(c, cx, cy, labelW, cr, "players", L"Players", s.players, 2, 8, 1, nullptr, [this](int v) { settings.players = v, pins = {}, changed(); }, L"",
                               L"The start locations of the map: 2 to 8");  // (the pins are of the bases' numbers for the players before)
                // (basesPerPlayer is the main and the expansions)
                cy = numberRow(c, cx, cy, labelW, cr, "bases", L"Expansions", s.basesPerPlayer - 1, 0, 7, 1, nullptr,
                               [this](int v) { settings.basesPerPlayer = v + 1, changed(); }, L"", L"Bases with no start location, for each player. The first is near the start location.");
                cy = numberRow(c, cx, cy, labelW, cr, "rush", L"Rush distance", s.rush, 0, 100, 1,
                               [this](int v) { return meleeRushTarget(std::clamp(settings.players, 2, 4), v) * settings.size / 128; }, setter(&MeleeSettings::rush),
                               L"tiles", L"Start to start by ground, close positions");
                cy = numberRow(c, cx, cy, labelW, cr, "mainf", L"Main minerals", s.mainFields, 5, 10, 1, nullptr, setter(&MeleeSettings::mainFields), L"", L"");
                cy = numberRow(c, cx, cy, labelW, cr, "expf", L"Expansion minerals", s.otherFields, 5, 10, 1, nullptr,
                               [this](int v) { settings.naturalFields = settings.otherFields = v, changed(); }, L"", L"");
            }
        }
    }

    // --- Advanced (closed by default): the rest of the settings, and the seed code.
    advancedRect = {};
    if (seeded()) {
        cy += scale(8);
        const draw::Rect hr{cx, cy, cr, cy + rowH};
        c.icon({cx, cy + (rowH - scale(16)) / 2, cx + scale(16), cy + (rowH + scale(16)) / 2}, int(advancedOpen ? UiIcon::ChevronDown : UiIcon::ChevronRight), kText,
               scale(16));
        c.text({cx + scale(22), cy, cr, cy + rowH}, L"Advanced", hot(hr) ? kAccent : kText, draw::kMiddle);
        hitAdd(hr, [this] { advancedOpen = !advancedOpen, invalidate(); }, advancedOpen ? L"Hide advanced settings" : L"Show advanced settings");
        hits_.back().name = L"Advanced";
        advancedRect = hr;
        cy += rowH;
    }
    const bool adv = seeded() && advancedOpen;
    if (adv && melee) {
        if (s.water > 0)
            cy = stepsRow(c, cx, cy, labelW, cr, L"Water place", genpage::kWaterPlace, s.waterCoast ? 1 : 0, [this](int v) { settings.waterCoast = v == 1, changed(); });
        cy = numberRow(c, cx, cy, labelW, cr, "scale", L"Land scale", s.landScale, 50, 200, 5, nullptr, setter(&MeleeSettings::landScale), L"%",
                       L"The size of the high ground's shapes and of the water");
        cy = numberRow(c, cx, cy, labelW, cr, "edges", L"Uneven edges", s.edges, 0, 100, 1, nullptr, setter(&MeleeSettings::edges), L"",
                       L"How uneven the edges of the high ground and of the coast are");
        cy = sectionRow(c, cx, cr, cy, L"Bases");
        cy = numberRow(c, cx, cy, labelW, cr, "mainsize", L"Main size", s.mainSize, 500, 1200, 50, nullptr, setter(&MeleeSettings::mainSize), L"tiles",
                       L"Tiles of the main's high ground. Most ladder maps: 800.");
        cy = numberRow(c, cx, cy, labelW, cr, "ramp", L"Ramp width", s.rampWidth, 1, 4, 1, nullptr, setter(&MeleeSettings::rampWidth), L"slopes",
                       L"Slopes of the main's ramp, where the cliff takes them");
        cy = numberRow(c, cx, cy, labelW, cr, "choke", L"Choke width", s.chokeWidth, 2, 8, 1, nullptr, setter(&MeleeSettings::chokeWidth), L"tiles",
                       L"Tiles across the natural's way out");
        cy = sectionRow(c, cx, cr, cy, L"Resources");
        cy = numberRow(c, cx, cy, labelW, cr, "mainf", L"Main minerals", s.mainFields, 5, 10, 1, nullptr, setter(&MeleeSettings::mainFields), L"", L"");
        cy = checkRow(c, cx, cy, labelW, cr, L"Main geyser", s.mainGeysers > 0, [this](bool v) { settings.mainGeysers = v ? 1 : 0, changed(); });
        cy = numberRow(c, cx, cy, labelW, cr, "natf", L"Natural minerals", s.naturalFields, 5, 10, 1, nullptr, setter(&MeleeSettings::naturalFields), L"", L"");
        cy = checkRow(c, cx, cy, labelW, cr, L"Natural geyser", s.naturalGeysers > 0, [this](bool v) { settings.naturalGeysers = v ? 1 : 0, changed(); });
        cy = numberRow(c, cx, cy, labelW, cr, "othf", L"Other minerals", s.otherFields, 5, 10, 1, nullptr, setter(&MeleeSettings::otherFields), L"", L"");
        cy = checkRow(c, cx, cy, labelW, cr, L"Other geyser", s.otherGeysers > 0, [this](bool v) { settings.otherGeysers = v ? 1 : 0, changed(); });
    }
    if (adv && s.kind == 4) {
        cy = stepsRow(c, cx, cy, labelW, cr, L"Smallest shape", genpage::kSmallest, s.shapeHalf ? 1 : 0, [this](int v) { settings.shapeHalf = v == 1, changed(); });
    }
    if (adv && s.kind == 5) {
        if (!s.imageTiles) {  // (tiles: no doodads, no patches)
            doodadsRow();
            cy = layerRows(c, cx, cy, labelW, cr);
        }
    }
    if (adv && s.kind == 3) {
        if (s.remixIsom)
            cy = checkRow(c, cx, cy, labelW, cr, L"Upside-down parts", s.remixFlip, [this](bool v) { settings.remixFlip = v, changed(); },
                          L"Parts of the map can also show top to bottom: more variety, less like the map");
        cy = sectionRow(c, cx, cr, cy, L"Contradictions");  // (when no tile fits: TER-117, TER-119)
        if (s.remixIsom) {
            cy = numberRow(c, cx, cy, labelW, cr, "rattempts", L"Attempts before restarting", s.remixAttempts, 0, 10000, 50, nullptr,
                           [this](int v) { settings.remixAttempts = v, changed(); }, L"",
                           L"When no tile fits, the remix backs up and retries. After this many attempts it restarts the map.");
            cy = numberRow(c, cx, cy, labelW, cr, "rgoback", L"Go back", s.remixGoBack, 1, 10, 1, [](int v) { return v * 4; },
                           [this](int v) { settings.remixGoBack = v, changed(); }, L"%",
                           L"How far back an attempt can go, in parts of the map. Further back helps on hard maps, but takes longer.");
            cy = numberRow(c, cx, cy, labelW, cr, "rrestarts", L"Restarts", s.remixRestarts, 1, 1000, 10, nullptr,
                           [this](int v) { settings.remixRestarts = v, changed(); }, L"",
                           L"How many times the remix starts the map again before it stops. Stop ends it at any time.");
        } else {  // (the map's own tiles: it repairs in place, and does not start again: TER-119)
            cy = numberRow(c, cx, cy, labelW, cr, "rtrepairs", L"Repairs before forcing a tile", s.remixTileRepairs, 1, 1000, 4, nullptr,
                           [this](int v) { settings.remixTileRepairs = v, changed(); }, L"",
                           L"When no tile fits, the remix makes the area round it again. After this many repairs at one place, it puts a tile there that does not fit.");
            cy = numberRow(c, cx, cy, labelW, cr, "rtfixes", L"Fix passes", s.remixTileFixes, 0, 50, 1, nullptr,
                           [this](int v) { settings.remixTileFixes = v, changed(); }, L"",
                           L"After the map is filled, how many times the remix makes the areas with tiles that do not fit again.");
            cy = numberRow(c, cx, cy, labelW, cr, "rttries", L"Tries", s.remixTileTries, 1, 100, 1, nullptr,
                           [this](int v) { settings.remixTileTries = v, changed(); }, L"",
                           L"When the result's terrain is far from the source map's, the remix makes the map again, up to this many times, and keeps the best.");
        }
    }
    seedRect = {};
    if (adv) {  // the seed code (the seed and the pins), Copy, and Unpin all when something is pinned
        cy = sectionRow(c, cx, cr, cy, L"Seed");
        label(L"Seed", L"The seed, or a seed code with the pins. Type or paste one, then Enter.");
        const std::wstring ct = tr(L"Copy");
        const int bw = kitpaint::buttonWidth(c, ct);
        const draw::Rect fr = fieldBox(cr - bw - scale(6));
        seedRect = fr;
        placeChild(seed_, fr, true);
        button(c, {cr - bw, cy + (rowH - bh) / 2, cr, cy + (rowH - bh) / 2 + bh}, ct, false, [this] { copySeed(); }, L"Copy the seed code: the seed and the pins");
        hits_.back().name = L"Copy";
        shownChoices.push_back({"copyseed", hits_.back().r});
        cy += rowH;
        if (const int n = int(pins.nodes.size() + pins.links.size()); n) {
            const std::wstring ut = tr(L"Unpin all") + std::wstring(L" (") + std::to_wstring(n) + L")";
            const draw::Rect r = kitpaint::smallButtonRect(c, cx + labelW, cy, rowH, ut);
            kitpaint::drawButtonFace(c, r, ut, kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hitAdd(r, [this] { unpinAll(); }, L"The bases, ramps and chokes that you moved or set go back to the seed");
            hits_.back().name = L"Unpin all";
            cy += rowH;
        }
        if (settings.kind != 5)
            cy = checkRow(c, cx, cy, labelW, cr, L"Retry with new seeds", retrySeeds, [this](bool v) { retrySeeds = v, seedRetries = 0, invalidate(); },
                          L"When a generation fails, the page tries new seeds (up to 5)");
    } else {
        placeChild(seed_, {}, false);
    }
    endColumn(cy, top, firstHit);
}

void NewPageView::paint(draw::Canvas& c) {
    if (covered) return;  // (the start page's window is over this one)
    if (zoomGlideStep()) invalidate();  // (the smooth zoom: a frame's step, then the next frame)
    loadTileset();
    if (flat() && loadedEra_ == settings.era && (tilesW <= 0 || flatKey_ != flatKey())) makeFlat();
    if (seeded() && !resultFor && !running_ && !userStop_ && (previews == 0 || stopped_ || resultKey_.empty())) request();  // (the first preview, or one that a close stopped)
    hits_.clear(), shownChoices.clear();
    const int W = width(), H = height();
    c.fill({0, 0, W, H}, kBg);
    const int pad = scale(stardraft::kit::kDialogPad), gap = scale(24), rowH = scale(stardraft::kit::kFormRowH), bh = scale(stardraft::kit::kButtonH);
    const int x0 = pad, right = W - pad - (bar_.visible() ? scale(stardraft::kit::kScrollBarW) : 0);
    int top = pad;
    {  // the title: the kind of the page, and what Create makes
        const IsomTerrainTable* table = IsomTerrainTable::forEra(settings.era);
        const std::wstring size = flat() ? std::to_wstring(w) + L" x " + std::to_wstring(h) : std::to_wstring(settings.size) + L" x " + std::to_wstring(settings.sizeH > 0 ? settings.sizeH : settings.size);
        std::wstring sub = std::wstring(tr(kTilesetNames[settings.era & 7])) + L"  \x00B7  " + size + L"  \x00B7  ";
        if (gameMod) sub = projectFolder().make_preferred().wstring();
        else if (copyMap) sub = fromMapText().empty() ? std::wstring(tr(L"Copy of a map")) : std::wstring(tr(L"Copy of")) + L" " + fs::path(fromMapText()).filename().wstring();
        else if (flat()) sub += std::wstring(tr(L"Blank")) + L": " + widen(table ? table->terrainName(terrainId()) : "");
        else sub += tr(settings.kind == 5 ? L"From an image" : settings.kind == 3 ? L"Remix" : settings.blank ? L"Blank" : L"Noise");
        top = kitpaint::drawTitle(c, x0, pad, right, {}, true, gameMod ? UiIcon::Assets : project ? UiIcon::Project : UiIcon::Map, cosmonarchy ? kCosmonarchyName : kKindNames[gameMod ? kModCard : project ? 1 : 0],
                                  sub, false)
                  .next +
              scale(8);
    }
    const int footTop = H - (bh + 2 * pad);
    bodyTop_ = top, bodyBottom_ = footTop - scale(4), bodyH_ = std::max(1, bodyBottom_ - bodyTop_);
    // The columns: Start from and Features (180), the preview (a square, as large as the page's height lets it be, with
    // its rows under it), and the settings in the width that is left (at least 400, at most 560).
    const int leftW = scale(180), midX = x0 + leftW + gap, ctrlMin = scale(400), ctrlMax = scale(560);
    const int under = !seeded() ? rowH : (bh + scale(8)) * (settings.kind == 0 ? 2 : 1) + 2 * rowH;
    const int side = std::max(scale(240), std::min(right - midX - gap - ctrlMin, bodyBottom_ - top - under - scale(8)));
    const int ctrlW = std::clamp(right - midX - side - gap, ctrlMin, ctrlMax);
    leftColumn(c, x0, top, x0 + leftW);
    const draw::Rect pv{midX, top, midX + side, top + side};
    previewRect = gameMod ? draw::Rect{} : pv;
    int cardsH = 0;
    if (gameMod) {
        widgets_.clear(), shownWidgets.clear();
        c.pushClip({pv.left, bodyTop_, pv.right, bodyBottom_});
        cardsH = modMapCards(c, pv.left, top - scroll, pv.right);
        c.popClip();
    } else if (copyMap) paintCopy(c, pv);
    else if (flat()) paintFlat(c, pv);
    else paintPreview(c, pv), paintProgress(c, pv);
    if (!gameMod) zoomButtons(c, pv), underPreview(c, pv.left, pv.right, pv.bottom + scale(8));
    const int cx = pv.right + gap, cr = std::min(right, cx + ctrlW);
    c.pushClip({cx - scale(8), bodyTop_, W, bodyBottom_});
    if (gameMod) modColumn(c, cx, cr, top), height_ = std::max(height_, cardsH);
    else rightColumn(c, cx, cr, top);
    c.popClip();
    // The bar: what is wrong with the choices (at the left), Cancel and Create (at the right).
    c.fill({0, footTop, W, footTop + 1}, kBorder);
    warning = problem();
    createEnabled = warning.empty();
    const int by = footTop + pad, cw = kitpaint::buttonWidth(c, tr(L"Cancel")), crw = kitpaint::buttonWidth(c, tr(L"Create")), bgap = scale(stardraft::kit::kButtonGap);
    cancelRect = {W - pad - cw, by, W - pad, by + bh};
    createRect = {cancelRect.left - bgap - crw, by, cancelRect.left - bgap, by + bh};
    button(c, cancelRect, L"Cancel", false, [this] { cancelPage(); });
    button(c, createRect, L"Create", true, [this] { create(); },
           !createEnabled ? warning : gameMod ? std::wstring() : project ? std::wstring(L"Create project") : seeded() ? std::wstring(L"Make this map in a tab of its own, with its doodads") : std::wstring(L"Create map"),
           createEnabled);
    footer = {createRect.left, by, cancelRect.right, by + bh};
    if (!createEnabled) {
        c.icon({x0, by + (bh - scale(16)) / 2, x0 + scale(16), by + (bh + scale(16)) / 2}, int(UiIcon::Warning), kWarn, scale(16));
        c.text({x0 + scale(22), by, createRect.left - scale(16), by + bh}, warning, kWarn, draw::kMiddle | draw::kEllipsis);
    }
    // The scroll bar of the settings: while they are taller than their place, at the page's right edge.
    const bool bar = height_ > bodyH_;
    scroll = std::clamp(scroll, 0, std::max(0, height_ - bodyH_));
    if (bar) {
        bar_.setFrame({W - scale(stardraft::kit::kScrollBarW), bodyTop_, W, bodyBottom_});
        bar_.setRange(height_, bodyH_);
        bar_.setPos(scroll);
    }
    if (bar_.visible() != bar) bar_.setVisible(bar), invalidate();
}

// The pins with the open drag's widget at its place (in player 0's part), snapped to the rules.
MeleePins NewPageView::dragPins(std::wstring* why) const {
    MeleePins pins = this->pins;
    std::wstring snapMessage;
    const MeleeLayout& L = drag_.base;
    const Widget& w = drag_.w;
    auto finish = [&] {
        if (why) *why = snapMessage;
        return pins;
    };
    if (w.kind == Widget::Node || w.kind == Widget::Size) {
        if (w.index < 0 || size_t(w.index) >= L.nodes.size()) return finish();
        const MeleeNode& n = L.nodes[size_t(w.index)];
        float x0, y0;
        L.fromPlayer(n.player, n.x, n.y, x0, y0);  // (player 0's place of the node)
        MeleePins::Node p;
        p.slot = n.slot, p.x = x0, p.y = y0, p.radius = n.radius;
        if (const MeleePins::Node* old = pins.node(n.slot)) p = *old, p.removed = false;
        if (w.kind == Widget::Node) L.fromPlayer(n.player, drag_.x, drag_.y, p.x, p.y);
        else p.radius = std::clamp(genpageDist(drag_.x, drag_.y, n.x, n.y), 9.0f, 22.0f), p.x = x0, p.y = y0;
        if (!pins.node(n.slot)) pins.nodes.push_back(p);
        else *pins.node(n.slot) = p;
        // (the rules: a place that breaks one snaps to the nearest valid place, and says why)
        std::vector<std::pair<int, MeleeSnap>> snaps;
        const MeleeLayout after = meleeLayout(settings, seed, pins, &snaps);
        for (const auto& [slot, sn] : snaps)
            if (slot == n.slot && sn.moved) {
                snapMessage = sn.reason == "edge"   ? tr(L"Moved: too near the map's edge (or its copy is)")
                              : sn.reason == "copy" ? tr(L"Moved: too near its own copy across the symmetry")
                              : sn.reason == "main" ? tr(L"Moved: a natural stays next to its main")
                                                    : tr(L"Moved: too near another base");
                if (const int at = slotNode(after, n.slot); at >= 0) pins.node(n.slot)->x = after.nodes[size_t(at)].x, pins.node(n.slot)->y = after.nodes[size_t(at)].y;
            }
    } else if (w.kind == Widget::Feature) {
        if (w.index < 0 || size_t(w.index) >= pins.features.size()) return finish();
        float x0, y0;
        L.fromPlayer(w.player, drag_.x, drag_.y, x0, y0);  // (player 0's place of the copy)
        MeleePins::Feature& f = pins.features[size_t(w.index)];
        f.x = std::clamp(x0, 0.0f, float(L.width)), f.y = std::clamp(y0, 0.0f, float(L.height));
    } else if (w.kind == Widget::Ramp || w.kind == Widget::Choke) {
        if (w.index < 0 || size_t(w.index) >= L.links.size()) return finish();
        const MeleeLink& l = L.links[size_t(w.index)];
        // (the place round the main's edge or round the natural, in player 0's part: the angle from the default way)
        const int p0 = l.player;
        float mx, my;
        L.fromPlayer(p0, drag_.x, drag_.y, mx, my);
        const int a0 = L.nodeOf(0, w.kind == Widget::Ramp ? 0 : 1), n0 = L.nodeOf(0, 1);
        int src = -1;
        for (size_t i = 0; i < L.links.size(); ++i)
            if (L.links[i].player == 0 && L.links[i].kind == l.kind) src = int(i);
        if (a0 < 0 || n0 < 0 || src < 0) return finish();
        const MeleeNode& a = L.nodes[size_t(a0)];
        const MeleeLink& s0 = L.links[size_t(src)];
        const double cur = std::atan2(s0.dy, s0.dx), want = std::atan2(my - a.y, mx - a.x);
        double d = want - cur;
        while (d > 3.14159265358979) d -= 2 * 3.14159265358979;
        while (d < -3.14159265358979) d += 2 * 3.14159265358979;
        const double perUnit = w.kind == Widget::Ramp ? 0.61 : 1.05;
        MeleePins::Link p;
        p.slot = w.kind == Widget::Ramp ? 0 : 1;
        if (const MeleePins::Link* old = pins.link(p.slot)) p = *old;
        p.at = float(std::clamp(s0.at + d / perUnit, -1.0, 1.0));
        if (std::fabs(s0.at + d / perUnit) > 1.0) snapMessage = tr(L"Moved: as far round as the layout lets it go");
        if (!pins.link(p.slot)) pins.links.push_back(p);
        else *pins.link(p.slot) = p;
    }
    return finish();
}

// A feature at (x, y) (tiles, any player's part): a base, a town or an area (pinned, snapped to the rules), or high
// ground or a lake (in player 0's part: each player gets one).
void NewPageView::placeAt(int what, float x, float y) {
    const MeleeLayout& L = shownLayout();
    float x0, y0;
    int best = 0;  // (the player whose part it is: the nearest main)
    float bd = 1e9f;
    for (const MeleeNode& n : L.nodes)
        if (n.kind == MeleeNode::Main && genpageDist(x, y, n.x, n.y) < bd) bd = genpageDist(x, y, n.x, n.y), best = n.player;
    L.fromPlayer(best, x, y, x0, y0);
    snapMessage.clear();
    if (what == 1 || what == 2) {
        if (pins.features.size() >= 32) return host_.message(tr(L"At most 32 added features"));
        pins.features.push_back({what == 2 ? MeleePins::Feature::Lake : MeleePins::Feature::HighGround, x0, y0, what == 2 ? 7.0f : 8.0f});
        pinsChanged();
        return;
    }
    int slot = 100;
    for (const MeleePins::Node& p : pins.nodes) slot = std::max(slot, p.slot + 1);
    MeleePins::Node pn{slot, x0, y0, 0, false};
    pn.area = what == 3;
    pins.nodes.push_back(pn);
    std::vector<std::pair<int, MeleeSnap>> snaps;
    const MeleeLayout after = meleeLayout(settings, seed, pins, &snaps);
    for (const auto& [sl, sn] : snaps)
        if (sl == slot && sn.moved) {
            snapMessage = tr(L"Moved: the new base went to the nearest free place");
            if (const int at = slotNode(after, slot); at >= 0) pins.node(slot)->x = after.nodes[size_t(at)].x, pins.node(slot)->y = after.nodes[size_t(at)].y;
        }
    pinsChanged();
}

// The end of a widget's drag: its pin, snapped to the rules.
void NewPageView::dropWidget() {
    std::wstring why;
    pins = dragPins(&why);
    snapMessage = why;
    pinsChanged();
}

bool NewPageView::mouse(const draw::MouseEvent& e) {
    if (!drag_.on) rebuildWidgets();  // (a preview or a live layout that came after the last paint)
    const MeleeLayout& L = shownLayout();
    const draw::Rect mb = shownBox();
    const float k = previewRect.width() > 0 && L.width > 0 ? float(mb.width()) / float(L.width) : 1.0f;
    auto toTiles = [&](draw::Point p, float& x, float& y) { x = float(p.x - mb.left) / k, y = float(p.y - mb.top) / k; };
    const float rk = tilesW > 0 ? float(mb.width()) / float(tilesW) : 1.0f;
    if (baseDrag_ >= int(result.rings.size())) baseDrag_ = -1;
    switch (e.kind) {
    case draw::MouseKind::Move:
    case draw::MouseKind::Leave:
        if (baseDrag_ >= 0 && e.kind == draw::MouseKind::Move) {
            const MeleeResult::Ring& g = result.rings[size_t(baseDrag_)];
            if (baseDragSize_) baseDragR_ = std::clamp(float(std::hypot(e.pt.x - (mb.left + (g.x + 0.5f) * rk), e.pt.y - (mb.top + (g.y + 0.5f) * rk))) / rk, 6.0f, 20.0f);
            else baseDragX_ = float(e.pt.x - mb.left) / rk - 0.5f, baseDragY_ = float(e.pt.y - mb.top) / rk - 0.5f;
            baseDragMoved_ |= std::abs(e.pt.x - baseDragFrom_.x) + std::abs(e.pt.y - baseDragFrom_.y) > scale(3);
            invalidate();
            return true;
        }
        if (drag_.on && e.kind == draw::MouseKind::Move) {
            toTiles(e.pt, drag_.x, drag_.y);
            drag_.moved |= std::abs(e.pt.x - drag_.from.x) + std::abs(e.pt.y - drag_.from.y) > scale(3);
            if (drag_.moved) dragMoved();
            invalidate();
            return true;
        }
        if (panning_ && panGlide_ && e.kind == draw::MouseKind::Move) {  // (Pan map: the timer moves the map toward the mouse)
            panLast_ = e.pt;
            return true;
        }
        if (panning_ && e.kind == draw::MouseKind::Move) {  // (the zoomed map follows the mouse)
            panX = std::clamp(panX0_ - float(e.pt.x - panFrom_.x) / float(std::max(1, mb.width())), 0.0f, 1.0f);
            panY = std::clamp(panY0_ - float(e.pt.y - panFrom_.y) / float(std::max(1, mb.height())), 0.0f, 1.0f);
            invalidate();
            return true;
        }
        if (!dragKey_.empty() && e.kind == draw::MouseKind::Move) {
            if (const Hit* h = dragHit()) {
                const auto press = h->press;  // (a copy: a paint in the call makes the hits again)
                press(e.pt);
            }
            invalidate();
            return true;
        }
        invalidate();
        return false;
    case draw::MouseKind::Down:
    case draw::MouseKind::DoubleClick: {
        if (e.button == 1 && drag_.on) return true;  // (not while a drag is open: its widget's index stays)
        // The middle button on the zoomed preview: a drag moves the map, as in the map's view (on a base too: the left
        // button moves a base).
        if (e.button == 2) {
            if (!previewRect.contains(e.pt) || zoom <= 1 || drag_.on || copyMap) return previewRect.contains(e.pt);
            panning_ = true, panButton_ = 2, panFrom_ = panLast_ = e.pt, panGlide_ = !middleDrag;
            if (panGlide_ && !panTimer_) panTick();  // (Pan map: the steps start)
            panX0_ = panX = float((previewRect.left + previewRect.right) / 2 - mb.left) / float(std::max(1, mb.width()));
            panY0_ = panY = float((previewRect.top + previewRect.bottom) / 2 - mb.top) / float(std::max(1, mb.height()));
            if (host()) host()->capture(*this, true);
            return true;
        }
        if (e.button == 1) {  // right: unpin a pinned widget, else remove a base
            if (const int ri = ringAt(e.pt, false); ri >= 0) {  // (a base of the Bases section: back to the place that the seed gives)
                if (MeleePins::Node* p = pins.node(result.rings[size_t(ri)].orbit)) pins.nodes.erase(pins.nodes.begin() + (p - pins.nodes.data())), pinsChanged();
                return true;
            }
            const int wi = widgetAt(e.pt);
            if (wi < 0) return false;
            const Widget& w = widgets_[size_t(wi)];
            if (w.kind == Widget::Node) {
                const MeleeNode& n = L.nodes[size_t(w.index)];
                MeleePins::Node* p = pins.node(n.slot);
                if (n.pinned && p) {
                    pins.nodes.erase(pins.nodes.begin() + (p - pins.nodes.data()));
                    if (n.slot >= 100) {  // (an added base: unpinned, it goes)
                    }
                } else if (n.slot >= 2 && n.kind != MeleeNode::Main) {
                    pins.nodes.push_back({n.slot, 0, 0, 0, true});
                } else {
                    return true;
                }
                snapMessage.clear();
                pinsChanged();
                return true;
            }
            if (w.kind == Widget::Ramp || w.kind == Widget::Choke) {
                const int slot = w.kind == Widget::Ramp ? 0 : 1;
                if (MeleePins::Link* p = pins.link(slot)) pins.links.erase(pins.links.begin() + (p - pins.links.data())), pinsChanged();
                return true;
            }
            if (w.kind == Widget::Feature && w.index >= 0 && size_t(w.index) < pins.features.size()) {
                pins.features.erase(pins.features.begin() + w.index);
                snapMessage.clear();
                pinsChanged();
                return true;
            }
            return false;
        }
        if (e.button != 0) return false;
        // A button on the preview (the zoom): before the preview's own clicks.
        if (const int bi = hitAt(e.pt); bi >= 0 && previewRect.contains(e.pt)) {
            if (const auto click = hits_[size_t(bi)].click) click();
            invalidate();
            return true;
        }
        const int handle = ringAt(e.pt, true);  // a base of the Bases section: a drag of its handle sets its size, a drag of it moves it
        if (const int ri = handle >= 0 ? handle : ringAt(e.pt, false); ri >= 0) {
            baseDrag_ = ri, baseDragFrom_ = e.pt, baseDragMoved_ = false, baseDragSize_ = handle >= 0, baseDragR_ = result.rings[size_t(ri)].radius;
            baseDragX_ = result.rings[size_t(ri)].x, baseDragY_ = result.rings[size_t(ri)].y;
            if (host()) host()->capture(*this, true);
            return true;
        }
        // A feature waiting for its place: here.
        if (placing_ >= 0 && previewRect.contains(e.pt) && L.width > 0 && seeded()) {
            float x, y;
            toTiles(e.pt, x, y);
            const int what = placing_;
            placing_ = -1;
            placeAt(what, x, y);
            return true;
        }
        const int wi = widgetAt(e.pt);
        if (wi >= 0) {
            const Widget& w = widgets_[size_t(wi)];
            if (w.kind == Widget::Center) {  // the next symmetry for the players
                const std::vector<MeleeSymmetry> syms = meleeSymmetries(settings.players);
                auto it = std::find(syms.begin(), syms.end(), settings.symmetry);
                settings.symmetry = it == syms.end() || it + 1 == syms.end() ? syms.front() : *(it + 1);
                changed();
                return true;
            }
            drag_ = {};
            drag_.on = true, drag_.w = w, drag_.from = e.pt, drag_.base = L;
            toTiles(e.pt, drag_.x, drag_.y);
            if (host()) host()->capture(*this, true);
            return true;
        }
        // A double click on the preview's ground: a base there (pinned).
        if (e.kind == draw::MouseKind::DoubleClick && previewRect.contains(e.pt) && L.width > 0 && seeded()) {
            float x, y;
            toTiles(e.pt, x, y);
            placeAt(0, x, y);
            return true;
        }
        if (previewRect.contains(e.pt) && zoom > 1) {  // the zoomed map's ground: a drag moves it
            panning_ = true, panButton_ = 0, panFrom_ = e.pt, panX0_ = panX, panY0_ = panY;
            // (the pan's place as the box has it now: the edges clamp it)
            panX0_ = panX = float((previewRect.left + previewRect.right) / 2 - mb.left) / float(std::max(1, mb.width()));
            panY0_ = panY = float((previewRect.top + previewRect.bottom) / 2 - mb.top) / float(std::max(1, mb.height()));
            if (host()) host()->capture(*this, true);
            return true;
        }
        const int hi = hitAt(e.pt);
        if (hi < 0) return false;
        for (auto& [id, box] : boxes_)  // (a box being typed in: its number first, then the arrows, the slider ... set theirs)
            if (box->hasFocus())
                if (draw::Host* fh = box->host()) {
                    fh->focus(*this);
                    if (box->hasFocus()) commitBox(id);
                }
        const Hit h = hits_[size_t(hi)];  // (a copy: the call can paint the page, which makes the hits again)
        if (h.press) {
            dragKey_ = h.key;
            if (host()) host()->capture(*this, true);
            h.press(e.pt);
            invalidate();
            return true;
        }
        if (h.click) {
            h.click();
            invalidate();
            return true;
        }
        return false;
    }
    case draw::MouseKind::Up:
        if (baseDrag_ >= 0) {  // the base's new place: a pin of its orbit's first place (the copies follow by the symmetry)
            const MeleeResult::Ring g = result.rings[size_t(baseDrag_)];
            const bool moved = baseDragMoved_;
            baseDrag_ = -1, baseDragMoved_ = false;
            if (host()) host()->capture(*this, false);
            if (moved) {
                const float x = std::clamp(g.flipX ? tilesW - 1 - baseDragX_ : baseDragX_, 10.0f, float(tilesW - 11));
                const float y = std::clamp(g.flipY ? tilesH - 1 - baseDragY_ : baseDragY_, 8.0f, float(tilesH - 9));
                for (const MeleeResult::Ring& o : result.rings)  // (the other bases stay where they are: each gets a pin at its place)
                    if (!o.flipX && !o.flipY && !pins.node(o.orbit)) pins.nodes.push_back({o.orbit, o.x, o.y, 0, false});
                if (baseDragSize_) {  // (the size: the base's place stays)
                    if (MeleePins::Node* p = pins.node(g.orbit)) p->radius = baseDragR_;
                } else if (MeleePins::Node* p = pins.node(g.orbit)) {
                    p->x = x, p->y = y, p->removed = false;
                } else {
                    pins.nodes.push_back({g.orbit, x, y, 0, false});
                }
                pinsChanged();
            }
            invalidate();
            return true;
        }
        if (panning_) {
            if (e.button != panButton_) return true;  // (another button's release: the drag goes on)
            panning_ = false, panGlide_ = false;
            if (host()) host()->capture(*this, false);
            return true;
        }
        if (drag_.on) {
            const bool moved = drag_.moved;
            if (timer_)
                if (draw::Host* h = host()) h->cancelTimer(timer_), timer_ = 0;
            if (moved) dropWidget();  // (before the capture goes: captureLost ends the drag)
            drag_ = {};
            if (resultFor) liveOn_ = false;  // (the drag's preview came already: it is for the pins)
            if (host()) host()->capture(*this, false);
            invalidate();
            return true;
        }
        if (!dragKey_.empty()) {
            dragKey_.clear();
            if (host()) host()->capture(*this, false);
            invalidate();
            return true;
        }
        return false;
    case draw::MouseKind::Wheel: {
        const int notches = e.wheel > 0 ? 1 : -1;
        if (const int wi = widgetAt(e.pt); wi >= 0 && !e.exact) {  // the width of a ramp or a choke; a feature's size
            const Widget& w = widgets_[size_t(wi)];
            if (w.kind == Widget::Feature && w.index >= 0 && size_t(w.index) < pins.features.size()) {
                float& r = pins.features[size_t(w.index)].radius;
                r = std::clamp(r + float(notches), 4.0f, 24.0f);
                pinsChanged();
                return true;
            }
            if (w.kind == Widget::Ramp || w.kind == Widget::Choke) {
                const MeleeLink& l = L.links[size_t(w.index)];
                MeleePins::Link p;
                p.slot = w.kind == Widget::Ramp ? 0 : 1;
                if (const MeleePins::Link* old = pins.link(p.slot)) p = *old;
                else p.at = l.at;
                const float lo = w.kind == Widget::Ramp ? 1.0f : 2.0f, hi = w.kind == Widget::Ramp ? 4.0f : 8.0f;
                p.width = std::clamp(l.width + float(notches), lo, hi);
                if (!pins.link(p.slot)) pins.links.push_back(p);
                else *pins.link(p.slot) = p;
                pinsChanged();
                return true;
            }
        }
        if (previewRect.contains(e.pt)) {  // the preview: the wheel zooms (the place under the mouse stays)
            if (!e.exact) zoomBy(std::pow(1.2f, float(notches)), e.pt);
            return true;
        }
        if (mapsMax_ > 0 && mapsStrip_.contains(e.pt)) {  // (the added maps' row: to the side)
            const bool across = e.horizontal || (e.mods & draw::kShift);
            const int d = e.exact ? -int(std::lround(across ? e.panX : e.panY)) : int(std::lround(e.wheel * scale(96))) * (e.horizontal ? 1 : -1);
            mapsScroll_ = std::clamp(mapsScroll_ + d, 0, mapsMax_);
            invalidate();
            return true;
        }
        if (!e.exact && draw::wheelMayStep(e))  // (SHL-142: a scroll of the column past a control changes nothing)
            for (const Hit& h : hits_)
                if (h.wheel && h.r.contains(e.pt)) return draw::noteWheelStepped(), h.wheel(notches), invalidate(), true;
        const int by = e.exact ? -int(std::lround(e.panY)) : -int(std::lround(double(e.wheel) * scale(96)));
        scroll = std::clamp(scroll + by, 0, std::max(0, height_ - bodyH_));
        invalidate();
        return true;
    }
    default: return false;
    }
}

