// The Mod terrain mapper (views_isom_rules.inc): its painting (the sidebar, the example, the target, the tiles).

// The sidebar: a header per family, a row per terrain (its swatch, its name, "family · done/total", a progress bar, a
// draft mark), the game's borders last; the shown one in the selection colour.
void IsomRulesView::paintSide(draw::Canvas& c) {
    const int pad = scale(6);
    c.fill(side_, kPanel);
    sideScroll_ = std::clamp(sideScroll_, 0, std::max(0, sideTotal_ - side_.height()));
    if (sideTotal_ != sideBarTotal_ || side_.height() != sideBarPage_) sideBar_.setRange(sideTotal_, side_.height()), sideBarTotal_ = sideTotal_, sideBarPage_ = side_.height();
    sideBar_.setPos(sideScroll_);
    c.pushClip(side_);
    if (mapper_ && sideRows_.empty() && !loading_)  // (no terrains yet)
        c.text({side_.left + scale(12), side_.top + scale(12), side_.right - scale(12), side_.top + scale(120)},
               search_.text().empty() ? L"No terrains yet. Click New terrain to start one: pick a template (a game border of any tileset) and a border, then put tiles in its rects from the tile grid."
                                      : L"No terrains match the search.",
               kDim, draw::kWrap);
    const draw::Color kDraft = 0x50AAF0;  // (COLORREF: a warm orange)
    for (size_t i = 0; i < sideRows_.size(); ++i) {
        const SideRow& r = sideRows_[i];
        const int y = side_.top + r.y - sideScroll_;
        if (y + r.h < side_.top || y > side_.bottom) continue;
        if (r.value == kSideHeader) {
            c.fill({side_.left, y + r.h - 1, side_.right, y + r.h}, kBorder);
            c.text({side_.left + pad, y, side_.right - pad, y + r.h}, r.header, kDim, draw::kMiddle);
            continue;
        }
        const isomrules::ModTerrain* variant = variantOfRow(r.value);
        const bool selected = variant ? variantView_ == variant->id : (sel_ >= 0 && r.value == sel_ && !variantView_) || (std_ >= 0 && r.value == -1 - std_);
        if (selected) c.fill({side_.left, y, side_.right, y + r.h}, kSel);
        else if (int(i) == sideHover_) c.fill({side_.left, y, side_.right, y + r.h}, kCtlHot);
        const int sw = r.h - scale(12);
        if (variant) {  // (a variant: under its terrain, the terrain's tiles on the variant's ground)
            const int x = side_.left + pad + sw + scale(8);
            c.fill({side_.left + pad + sw / 2, y, side_.left + pad + sw / 2 + scale(1), y + r.h}, kBorder);
            drawTile(c, terrainTile(variant->ground), {x - scale(4) - sw / 2, y + (r.h - sw / 2) / 2, x - scale(4), y + (r.h + sw / 2) / 2});
            c.text({x, y + scale(4), side_.right - pad, y + scale(22)}, widen(variant->name), selected ? kText : kDim, draw::kMiddle | draw::kEllipsis);
            const int p = indexOfId(variant->variantOf);
            c.text({x, y + scale(22), side_.right - pad, y + scale(36)}, L"Variant  \x00b7  the tiles of " + (p >= 0 ? widen(rules().terrains[size_t(p)].t.name) : std::wstring(L"?")), kDim,
                   draw::kMiddle | draw::kEllipsis);
            continue;
        }
        // (a row made before the rules changed (a paint behind a file dialog): no terrain to show yet)
        if (r.value >= int(rules().terrains.size()) || (r.value < 0 && size_t(-1 - r.value) >= stdPairs_.size())) continue;
        drawTile(c, swatchOf(r.value), {side_.left + pad, y + scale(6), side_.left + pad + sw, y + scale(6) + sw});
        if (r.value >= 0)  // (the bordering terrain: its tile in the bottom right corner, framed)
            if (const uint16_t gt = terrainTile(rules().terrains[size_t(r.value)].t.ground)) {
                const int b = sw * 9 / 20, bx = side_.left + pad + sw - b, by = y + scale(6) + sw - b;
                c.fill({bx - scale(1), by - scale(1), bx + b, by + b}, kPanel);
                drawTile(c, gt, {bx, by, bx + b, by + b});
            }
        const int x = side_.left + pad + sw + scale(8);
        if (r.value < 0) {
            c.text({x, y, side_.right - pad, y + r.h}, stdName(-1 - r.value), selected ? kText : kDim, draw::kMiddle | draw::kEllipsis);
            continue;
        }
        const auto& m = rules().terrains[size_t(r.value)].t;
        const auto [done, total] = stardraft::terrainrules::completeness(tplTs(m), m);
        c.text({x, y + scale(4), side_.right - pad - (m.draft ? scale(40) : 0), y + scale(22)}, widen(m.name), selected ? kText : kText, draw::kMiddle | draw::kEllipsis);
        if (m.draft) c.text({side_.right - pad - scale(38), y + scale(4), side_.right - pad, y + scale(22)}, L"Draft", kDraft, draw::kMiddle | draw::kRight);
        c.text({x, y + scale(22), side_.right - pad, y + scale(36)}, (mapper_ ? isomrules::archetypeName(archetypeOfValue(r.value)) : isomrules::familyName(familyOfValue(r.value))) + L"  \x00b7  " + std::to_wstring(done) + L"/" + std::to_wstring(total) + L" Rects",
               kDim, draw::kMiddle | draw::kEllipsis);
        const int bx0 = x, bx1 = side_.right - pad, by = y + r.h - scale(5);  // (the progress: done of total)
        c.fill({bx0, by, bx1, by + scale(2)}, kBorder);
        if (total > 0) c.fill({bx0, by, bx0 + (bx1 - bx0) * done / total, by + scale(2)}, done == total ? kAccent : kDraft);
    }
    c.popClip();
    c.fill({side_.left, side_.top, side_.right, side_.top + 1}, kBorder);
}

void IsomRulesView::layout() {
    const int pad = scale(8), barH = scale(stardraft::kit::kButtonH), W = width(), H = height(), headH = scale(34), barW = scale(stardraft::kit::kScrollBarW);
    // (the tiles' size can change (a column resized): the row at the top of Mod tiles and Template tiles stays there)
    const int oldCell = laidOut_ ? palCell() : 0;
    const struct Keep {
        IsomRulesView& v;
        int oldCell, pad;
        ~Keep() {
            const int cell = v.palCell();
            if (oldCell <= 0 || cell <= 0 || cell == oldCell) return;
            auto keep = [&](int& scroll, int off) {  // (off: the grid's top margin)
                const double row = double(scroll - off) / oldCell;
                scroll = std::max(0, int(row * cell + off + 0.5));
            };
            if (v.palette_.height() > 0) keep(v.palScroll_, 0), v.palScroll_ = std::min(v.palScroll_, v.palScrollMax());
            if (v.matchArea_.height() > 0) keep(v.matchScroll_, pad);  // (paintMatch keeps it in range)
        }
    } keepRows{*this, oldCell, pad};
    laidOut_ = true;
    const int menuH = scale(28);  // (the menu bar, as the main window's)
    bar_.setFrame({0, 0, W, menuH});
    int x = pad;
    auto put = [&](draw::View& v, int w) { v.setFrame({x, menuH + pad, x + w, menuH + pad + barH}), x += w + pad; };
    x += scale(52);  // ("Tileset", painted)
    put(era_, scale(150));
    if (pageOn_) eyesButton_.setFrame({0, 0, 0, 0});
    else put(eyesButton_, EyeMenuButton::preferredWidth());
    const int top = menuH + pad * 2 + barH;
    // The columns in their order: each its own width, the flexible one (the example, else the last shown) the rest.
    int flex = colShown_[kColExample] ? int(kColExample) : -1;
    for (int i = 3; i >= 0 && flex < 0; --i)
        if (colShown_[colOrder_[i]]) flex = colOrder_[i];
    flex_ = flex, colsTop_ = top;
    int fixed = 0, shownFixed = 0;
    for (int c = 0; c < 4; ++c)
        if (colShown_[c] && c != flex) fixed += scale(colW_[c]), ++shownFixed;
    // (a window too narrow for the widths: the fixed columns give way in proportion, the flexible one keeps its least)
    const int room = std::max(shownFixed * minColW(false), W - minColW(true));
    auto widthOf = [&](int c) { return fixed > room ? std::max(minColW(false), scale(colW_[c]) * room / fixed) : scale(colW_[c]); };
    int used = 0;
    for (int c = 0; c < 4; ++c)
        if (colShown_[c] && c != flex) used += widthOf(c);
    const int flexW = std::max(minColW(true), W - used);
    int cx = 0;
    edges_.clear();
    int prev = -1;
    for (int i = 0; i < 4; ++i) {
        const int c = colOrder_[i];
        if (!colShown_[c]) {
            colHead_[c] = colBody_[c] = {0, 0, 0, 0};
            continue;
        }
        if (prev >= 0) edges_.push_back({cx, prev, c});
        const int w = c == flex ? flexW : widthOf(c);
        colHead_[c] = {cx, top, cx + w, top + headH}, colBody_[c] = {cx, top + headH, cx + w, H - statusH()};
        cx += w, prev = c;
    }
    // (Rectangle match: Template tiles as wide as 16 tiles of Mod tiles' size, its group numbers' margin and a gap; the two
    // columns side by side share their room: Mod tiles has the margin, 16 tiles, its minimap (2 tiles) and its bar)
    matchCell_ = 0, cmpOn_ = false;
    if (matchMode_ && mapper_ && colShown_[kColRects] && colShown_[kColExample] && colShown_[kColTiles]) {
        draw::Rect &eh = colHead_[kColExample], &eb = colBody_[kColExample], &th = colHead_[kColTiles], &tb = colBody_[kColTiles];
        const int margin = scale(38), total = eb.width() + tb.width();
        // (one tile size for both, the largest that gives each its 16 columns: Template tiles its margin, 16 tiles, a gap
        // and its bar; Mod tiles its margin, 16 tiles, its minimap (2 tiles) and its bar; what is left: Mod tiles')
        const int cell = std::max(scale(8), (total - 2 * margin - pad - scale(2) - 2 * barW) / 34);
        int ew = std::min(margin + 16 * cell + pad + barW, total - minColW(false));
        matchCell_ = cell;
        cmpOn_ = eb.right == tb.left || tb.right == eb.left;  // (the compare pane under both: only side by side)
        if (eb.right == tb.left && ew > 0) {
            eh.right = eb.right = eh.left + ew, th.left = tb.left = eh.right;
            std::erase_if(edges_, [](const Edge& ed) { return ed.a == kColExample && ed.b == kColTiles; });  // (its width is set: no drag)
        } else if (tb.right == eb.left && ew > 0) {
            eh.left = eb.left = eh.right - ew, th.right = tb.right = eh.left;
            std::erase_if(edges_, [](const Edge& ed) { return ed.a == kColTiles && ed.b == kColExample; });
        }
    }
    {  // (the header buttons: at the header's right)
        const int bw = scale(170), by = top + (headH - barH) / 2;
        const draw::Rect& t = colHead_[kColTiles];
        minePick_.setFrame(t.width() > 0 ? draw::Rect{std::max(t.left + scale(60), t.right - pad - bw), by, t.right - pad, by + barH} : draw::Rect{0, 0, 0, 0});
        const int pr = minePick_.frame().left - pad;  // (the pick's width when there is room for it; else in Edit and Ctrl+T only)
        pairPick_.setFrame(t.width() > 0 && pr - scale(120) >= t.left + scale(60) ? draw::Rect{pr - scale(120), by, pr, by + barH} : draw::Rect{0, 0, 0, 0});
    }
    const draw::Rect none{0, 0, 0, 0};
    {  // Terrains: the search, the list with its bar, New terrain at the bottom.
        const draw::Rect& b = colBody_[kColTerrains];
        if (b.width() > 0) {
            search_.setFrame({b.left + pad, b.top + pad, b.right - pad, b.top + pad + barH});
            side_ = {b.left + pad, b.top + pad * 2 + barH, b.right - pad - barW, b.bottom - pad * 2 - barH};
            sideBar_.setFrame({side_.right, side_.top, side_.right + barW, side_.bottom});
            newTerrain_.setFrame({b.left + pad, b.bottom - pad - barH, b.right - pad, b.bottom - pad});
            revealSideRow();
        } else side_ = none, search_.setFrame(none), sideBar_.setFrame(none), newTerrain_.setFrame(none);
    }
    check_ = colBody_[kColRects];  // Rects: the checklist.
    {  // Example: the Bordering box and the terrain's line, the example, the target's strip, the reference row.
        const draw::Rect& b = colBody_[kColExample];
        // (the mapper's New terrain page: the whole column, header and all)
        // (and the Rects column beside it: no terrain's rects while it shows)
        draw::Rect pageRect = b.width() > 0 ? draw::Rect{b.left, colHead_[kColExample].top, b.right, b.bottom} : none;
        if (const draw::Rect& r = colBody_[kColRects]; r.width() > 0 && pageRect.width() > 0 && (r.right == pageRect.left || r.left == pageRect.right))
            pageRect.left = std::min(pageRect.left, r.left), pageRect.right = std::max(pageRect.right, r.right);
        newPage_.setFrame(pageOn_ ? pageRect : none);
        for (draw::View* v : std::initializer_list<draw::View*>{&ground_, &refPick_, &refShow_, &refOpacity_})  // (under the page: out of the Tab order too)
            v->setVisible(!pageOn_);
        if (b.width() > 0 && !pageOn_) {
            ground_.setFrame({b.left + scale(90), b.top + scale(4), std::min(b.right - pad, b.left + scale(300)), b.top + scale(4) + barH});
            // (the mode: Canvas puzzle or Rectangle match, at the row's right when there is room)
            modePick_.setFrame(none);  // (the Mod terrain mapper has Rectangle match only: no mode to pick)
            const int refH = barH + pad;
            refRow_ = {b.left, b.bottom - refH, b.right, b.bottom};
            strip_ = {b.left, refRow_.top - scale(84), b.right, refRow_.top};
            modeBar_ = {b.left, strip_.top - scale(24), b.right, strip_.top};
            puzzle_ = {b.left, b.top + scale(8) + barH, b.right, modeBar_.top};
            matchArea_ = {0, 0, 0, 0};
            matchBar_.setFrame(none);
            shiftBack_.setFrame(none), shiftOn_.setFrame(none), shiftLabel_ = borderLabel_ = none;
            if (matchColumns()) {  // (Rectangle match: the canvas in the Rects column with its reference row under it (two lines: the overlay
                                   // and its opacity, then the reference); the template's tiles here; no checklist)
                const draw::Rect& rb = colBody_[kColRects];
                strip_ = modeBar_ = none, ground_.setFrame(none);
                matchArea_ = {b.left, b.top, b.right - barW, b.bottom - cmpH()};
                matchBar_.setFrame({b.right - barW, b.top, b.right, b.bottom - cmpH()});
                refRow_ = {rb.left, rb.bottom - 2 * barH - 2 * pad, rb.right, rb.bottom};
                // (a row over the canvas: Border (the bordering terrain), then Shift tiles (the edge tiles' offset))
                const int ty = rb.top + pad / 2, lw = scale(54);
                borderLabel_ = {rb.left + pad, ty, rb.left + pad + lw, ty + barH};
                const int sw = barH, sx = rb.right - pad - 2 * sw - scale(4);
                shiftLabel_ = kShiftTiles ? draw::Rect{sx - scale(80), ty, sx - scale(4), ty + barH} : draw::Rect{rb.right - pad, ty, rb.right - pad, ty + barH};
                ground_.setFrame({borderLabel_.right, ty, std::max(borderLabel_.right + scale(60), std::min(shiftLabel_.left - pad, borderLabel_.right + scale(260))), ty + barH});
                if (kShiftTiles) shiftBack_.setFrame({sx, ty, sx + sw, ty + barH}), shiftOn_.setFrame({sx + sw + scale(4), ty, sx + 2 * sw + scale(4), ty + barH});
                else shiftBack_.setFrame(none), shiftOn_.setFrame(none), shiftLabel_ = none;
                puzzle_ = {rb.left, ty + barH + pad / 2, rb.right, refRow_.top}, check_ = {0, 0, 0, 0};
                const int ry = refRow_.top + pad / 2;
                int rx = rb.left + pad;
                refShow_.setFrame({rx, ry, rx + scale(130), ry + barH}), rx += scale(130) + pad;
                refOpacity_.setFrame({rx, ry + scale(4), std::min(rb.right - pad, rx + scale(90)), ry + barH - scale(4)});
                refPick_.setFrame({rb.left + pad, ry + barH + pad / 2, rb.right - pad, ry + 2 * barH + pad / 2});
            } else {
                int rx = b.left + pad;
                const int ry = refRow_.top + pad / 2;
                refShow_.setFrame({rx, ry, rx + scale(130), ry + barH}), rx += scale(130) + pad;
                refOpacity_.setFrame({rx, ry + scale(4), rx + scale(90), ry + barH - scale(4)}), rx += scale(90) + pad;
                refPick_.setFrame({rx, ry, std::max(rx + scale(60), std::min(rx + scale(240), b.right - pad)), ry + barH});  // (its own width, not the row's)
            }
        } else puzzle_ = strip_ = refRow_ = modeBar_ = matchArea_ = shiftLabel_ = borderLabel_ = none, shiftBack_.setFrame(none), shiftOn_.setFrame(none), matchBar_.setFrame(none), ground_.setFrame(none), refShow_.setFrame(none), refOpacity_.setFrame(none), refPick_.setFrame(none),
               modePick_.setFrame(none);
        modePick_.setVisible(false);
    }
    {  // Tiles: the group picker, the palette with its bar at its right.
        const draw::Rect& b = colBody_[kColTiles];
        if (b.width() > 0) {
            row_.setFrame({b.left + pad, b.top + pad, b.right - pad, b.top + pad + barH});
            const int py = b.top + pad * 2 + barH;
            int mmW = 2 * std::max(scale(8), (b.right - barW - b.left - scale(38) - scale(2)) / 18);  // (the minimap: between the tiles and their bar, as wide as 2 columns of tiles)
            if (matchCell_ > 0) mmW = std::max(2 * matchCell_, b.width() - barW - scale(38) - scale(2) - 16 * matchCell_);  // (Rectangle match: the tiles at the shared size, the minimap the rest)
            const int bottom = b.bottom - cmpH();  // (Rectangle match: the compare pane under it)
            palette_ = {b.left, py, b.right - barW - mmW, bottom}, palBar_.setFrame({b.right - barW, py, b.right, bottom});
            minimap_ = {palette_.right, py, b.right - barW, bottom};
        } else palette_ = minimap_ = none, palBar_.setFrame(none), row_.setFrame(none);
    }
    cmp_ = none;
    if (cmpH() <= 0) cmpAccept_.setFrame(none), cmpAlt_.setFrame(none), cmpAll_.setFrame(none), allPick_.setFrame(none), cmpClear_.setFrame(none), cmpMirror_.setFrame(none);  // (paintCompare places them)
    if (cmpH() > 0) {
        const draw::Rect &eb = colBody_[kColExample], &tb = colBody_[kColTiles];
        cmp_ = {std::min(eb.left, tb.left), eb.bottom - cmpH(), std::max(eb.right, tb.right), eb.bottom};
    }
}

void IsomRulesView::paint(draw::Canvas& c) {
    if (eyesShot_ > -2 && host()) openEyes(), eyes_.setHot(std::exchange(eyesShot_, -2));
    if (refsDue_ && !refPick_.listOpen()) refsDue_ = false, fillRefs();  // (the Reference list closed: its new tiles)
    c.nearest(true);  // (the tiles, the terrain canvas zoomed in: sharp pixels)
    paintBody(c);
    paintMatchGhost(c);
    c.nearest(false);
    if (modeBar_.width() > 0 && terrain()) {  // (the terrain view's mode)
        const int pad = scale(8), b = brushValue();
        c.fill(modeBar_, kPanel), c.fill({modeBar_.left, modeBar_.top, modeBar_.right, modeBar_.top + 1}, kBorder);
        const auto* t = terrain();
        const bool sel = target_ >= 0 && target_ < int(t->t.pieces.size());
        const std::wstring mode = b >= 0 ? L"Brush" : L"Selection";
        std::wstring what = b >= 0 ? std::to_wstring(b >> 4) + L"." + std::to_wstring(b & 15) + L"-" + std::to_wstring((b & 15) + 1) + L"  \x00b7  Click or drag on slots to paint. Esc: clear"
                                : sel   ? L"Rect " + std::to_wstring(t->t.pieces[size_t(target_)][0]) + L"  \x00b7  Ctrl+arrows or a click in Tiles set its tiles; Shift+click: the whole row. Esc: clear"
                                        : std::wstring(kBrushMode ? L"Click a slot to select it, or a tile in Tiles to paint with it" : L"Click a slot to select it");
        const int mw = c.measure(mode) + 2 * pad;
        int right = modeBar_.right - pad;
        if (hoverPiece() >= 0) {  // (the slot under the mouse: its rect, role and tiles in place of the hint)
            const auto& q = t->t.pieces[size_t(hoverPiece())];
            std::wstring role;
            for (const CheckRow& r : checkRows())
                if (r.group == q[0]) { role = isomrules::titleCase(r.role); break; }
            auto tile = [](uint16_t v) { return isomrules::nullHalf(v) ? std::wstring(L"NULL") : std::to_wstring(v >> 4) + L"." + std::to_wstring(v & 15); };
            const std::wstring info = L"Rect " + std::to_wstring(q[0]) + (role.empty() ? L"" : L"  \x00b7  " + role) + L"  \x00b7  " + tile(q[1]) + L" " + tile(q[2]);
            what = info, right = -1;
        }
        c.fill({modeBar_.left + pad / 2, modeBar_.top + scale(4), modeBar_.left + pad / 2 + mw, modeBar_.bottom - scale(3)}, b >= 0 ? 0x30C8FF : kAccent, 60);
        c.text({modeBar_.left + pad / 2, modeBar_.top, modeBar_.left + pad / 2 + mw, modeBar_.bottom}, mode, 0xFFFFFF, draw::kCenter | draw::kMiddle);
        c.text({modeBar_.left + mw + pad, modeBar_.top, modeBar_.right - pad, modeBar_.bottom}, what, right < 0 ? kText : kDim, draw::kMiddle | draw::kEllipsis);
    }
    // The lines between the columns, over everything: the one under the mouse or dragged is wide and in the accent.
    for (size_t i = 0; i < edges_.size(); ++i) {
        const int x = edges_[i].x;
        const bool hot = int(i) == dragEdge_ || (dragEdge_ < 0 && int(i) == hoverEdge_);
        if (hot) c.fill({x - scale(2), colsTop_, x + scale(2), height() - statusH()}, kAccent);
        else c.fill({x, colsTop_, x + 1, height() - statusH()}, kBorderHot);
    }
}

void IsomRulesView::paintBody(draw::Canvas& c) {
    const int W = width(), H = height(), pad = scale(8);
    const draw::Color kBorrowed = 0xFFA05A, kHole = 0x4650E6;  // (COLORREF: a blue, a red)
    (void)H;
    c.fill({0, 0, W, H}, kBg);
    if (!laidOut_) layout();
    updateMenus(), syncButtons();
    const int menuH = bar_.frame().bottom;
    c.fill({0, menuH, W, menuH + 1}, kBorder);
    c.text({pad, menuH + pad, era_.frame().left - scale(6), menuH + pad + scale(stardraft::kit::kButtonH)}, L"Tileset", kDim, draw::kMiddle);
    {  // The status bar: the last message at the left; the file and its state at the right.
        const draw::Rect sb{0, H - statusH(), W, H};
        c.fill(sb, kPanel), c.fill({0, sb.top, W, sb.top + 1}, kBorder);
        const std::wstring file = file_.empty() ? std::wstring(L"Untitled") : file_.filename().wstring();
        // (the file edited: its whole path; its name alone when the path does not fit)
        std::wstring shown = file_.empty() ? std::wstring(mapper_ ? L"Mod terrain mapper (no file: Save as to keep it)" : L"Rules in use (no file: Save as to keep them)") : file_.wstring();
        if (c.measure(shown) + 2 * pad > W / 2 && !file_.empty()) shown = file;
        shown += cmbwIsTerrainOverride(file_) ? L"  \x00b7  used by maps" : L"";
        const int fw = std::min(W / 2, c.measure(shown) + 2 * pad);
        c.text({sb.right - fw, sb.top, sb.right - pad, sb.bottom}, shown, kText, draw::kMiddle | draw::kRight | draw::kEllipsis);
        // (the title bar, as Windows programs show a file: an asterisk while it has unsaved changes)
        // (and the build: the version and the commit, for reports)
        if (const std::wstring title = (dirty_ ? L"*" : L"") + file + L" - " + windowName() + L" - " + widen(stardraft::buildVersion()) + L" (" +
                                       widen(stardraft::buildCommit()) + L")";
            title != title_)
            title_ = title, shellSetTerrainMapperTitle(title);
        c.text({pad, sb.top, sb.right - fw - pad, sb.bottom}, status_.empty() ? std::wstring(L"Ready") : status_, kDim, draw::kMiddle | draw::kEllipsis);
    }
    const auto* t = terrain();
    // The columns' headers: the name at the left, the column's own switch at the right (the right-click menu moves or hides).
    for (int col = 0; col < 4; ++col) {
        if (!colShown_[col]) continue;
        const draw::Rect& h = colHead_[col];
        c.fill(h, kPanel);
        c.fill({h.left, h.bottom - 1, h.right, h.bottom}, kBorder);
        c.text({h.left + pad, h.top, h.right - pad, h.bottom}, colTitle(col), kText, draw::kMiddle);
        std::wstring right;
        draw::Color tone = kDim;
        if (col == kColTerrains) right = verifiedText();
        else if (col == kColExample && t && matchArea_.width() <= 0)
            right = mapper_ && t->baseEra >= 0 ? L"Template: " + borderTitle(t->baseEra, t->baseGround, t->baseTerrain)
                                                : (mapper_ ? isomrules::archetypeName(archetypeOfValue(sel_)) : isomrules::familyName(family_)) + L" \x00b7 " + templateName();
        if (!right.empty()) c.text({h.left + pad, h.top, h.right - pad, h.bottom}, right, tone, draw::kMiddle | draw::kRight | draw::kEllipsis);
    }
    if (side_.width() > 0) paintSide(c);
    if (puzzle_.width() > 0 && matchArea_.width() <= 0) {
        const draw::Rect& eb = puzzle_;  // (the Bordering row: over the Example column's area)
        c.text({eb.left + pad, eb.top - scale(stardraft::kit::kButtonH) - pad, eb.left + scale(88), eb.top - pad}, L"Bordering", kDim, draw::kMiddle);
        if (t || std_ >= 0)
            c.text({std::min(eb.right - pad, ground_.frame().right + pad), eb.top - scale(stardraft::kit::kButtonH) - pad,
                    modePick_.frame().width() > 0 ? modePick_.frame().left - pad : eb.right - pad, eb.top - pad},
                   t ? std::to_wstring(stardraft::terrainrules::completeness(tplTs(t->t), t->t).first) + L"/" + std::to_wstring(tmpl_.size()) + (t->t.draft ? L" \x00b7 Draft" : L" \x00b7 Verified")
                     : std::to_wstring(tmpl_.size()) + L" rects \x00b7 game border",
                   kDim, draw::kMiddle | draw::kRight | draw::kEllipsis);
    }
    // The puzzle: the examples, fit to the area; NULL holes framed red, the target orange, the hovered piece's places.
    c.fill(puzzle_, 0x151515);
    if (borderLabel_.width() > 0) c.text(borderLabel_, L"Border", kDim, draw::kMiddle);
    if (shiftLabel_.width() > 0) c.text(shiftLabel_, L"Shift tiles", kDim, draw::kMiddle | draw::kRight);
    if (matchMode_ && t && matchArea_.width() > 0) c.fill(matchArea_, 0x151515), paintMatch(c), paintCompare(c), paintCompareKeys(c);
    else if (cmpAccept_.frame().width() > 0 || cmpAlt_.frame().width() > 0 || cmpAll_.frame().width() > 0 || cmpClear_.frame().width() > 0)
        cmpAccept_.setFrame({0, 0, 0, 0}), cmpAlt_.setFrame({0, 0, 0, 0}), cmpAll_.setFrame({0, 0, 0, 0}), allPick_.setFrame({0, 0, 0, 0}), cmpClear_.setFrame({0, 0, 0, 0}), cmpMirror_.setFrame({0, 0, 0, 0});
    if (puzzle_.width() > 0 && picture_ && (t || std_ >= 0)) {
        const bool refShown = refOn_ && refPicture_ != nullptr, refAlone = refShown && refOpacity_.value() >= 100;
        int ox = 0, oy = 0;
        exampleOrigin(ox, oy);
        c.pushClip(puzzle_);
        const int pw = int(float(picture_->width()) * zoom_), ph = int(float(picture_->height()) * zoom_);
        c.bitmap(*picture_, {0, 0, picture_->width(), picture_->height()}, {ox, oy, ox + pw, oy + ph});
        const float ts = 32 * zoom_;
        auto rectOf = [&](const Place& p) {
            const int x = ox + int((p.tx - crop_.left) * ts), y = oy + int((p.ty - crop_.top) * ts);
            return draw::Rect{x, y, x + int(2 * ts), y + int(ts)};
        };
        auto halfOf = [](draw::Rect r, int half) {
            return half ? draw::Rect{(r.left + r.right) / 2, r.top, r.right, r.bottom} : draw::Rect{r.left, r.top, (r.left + r.right) / 2, r.bottom};
        };
        for (const Place& p : places_) {  // (each slot's working tiles: a NULL half black (the reference shows through
            // it), a tile changed since the example was painted over it)
            if (!t || refAlone) break;
            if (p.piece < 0 || p.piece >= int(t->t.pieces.size())) continue;
            const auto& q = t->t.pieces[size_t(p.piece)];
            for (int half = 0; half < 2; ++half) {
                if (cutTiles_.count({p.tx + half, p.ty})) continue;  // (taken off the canvas: the picture's ground)
                const uint16_t v = q[size_t(1 + half)];
                const int cx = p.tx + half - crop_.left, cy = p.ty - crop_.top;
                const size_t i = size_t(cy) * size_t(crop_.width()) + size_t(cx);
                if (isomrules::nullHalf(v)) drawTile(c, 0, halfOf(rectOf(p), half));
                else if (cx >= 0 && cy >= 0 && cx < crop_.width() && i < picIds_.size() && picIds_[i] != v) drawTile(c, v, halfOf(rectOf(p), half));
            }
        }
        if (refShown) c.bitmap(*refPicture_, {0, 0, refPicture_->width(), refPicture_->height()}, {ox, oy, ox + pw, oy + ph}, false, uint8_t(255 * refOpacity_.value() / 100));
        if (heights_ && !refAlone) paintHeights(c, ox, oy);
        if (static const bool showStrays = std::getenv("STARDRAFT_SHOW_STRAYS") != nullptr; showStrays)  // (tools/isom_canvas_sweep.py)
            for (const auto& [x, y] : strayTiles_) {
                const int sx = ox + int((x - crop_.left) * ts), sy = oy + int((y - crop_.top) * ts);
                c.frame({sx, sy, sx + int(ts), sy + int(ts)}, 0x2020FF, scale(2));
            }
        if (t && matchMode_ && !refAlone && ovWalk_ && !building_)  // (Walkability: the parts that differ from the template)
            for (const MatchCell& m : matchCells_)
                for (const MatchTarget& x : m.targets)
                    if (const uint16_t v = matchTile(x); !isomrules::nullHalf(v)) {
                        const int pi = matchPiece(x.g, x.k);
                        for (const Place& p : places_)
                            if (p.piece == pi) paintWalkDiffers(c, m.v, v, halfOf(rectOf(p), x.h));
                    }
        if (t && matchMode_ && !refAlone && !building_) {  // (Ctrl over a mod tile: what a click puts in)
            updatePreview();
            for (const Place& p : places_)
                for (int h = 0; h < 2; ++h)
                    if (const auto it = previewHalves_.find({p.piece, h}); it != previewHalves_.end()) {
                        drawTile(c, it->second, halfOf(rectOf(p), h));
                        c.frame(halfOf(rectOf(p), h), kAccent, 1);
                    }
        }
        if (t && ovJoins_ && !refAlone && matchMode_ && !building_ && previewHalves_.empty()) {  // (Unjoined edges: a bar on each edge; while the canvas is made again, its places are the old pieces')
            updateBadJoins();
            const int w = std::max(2, scale(3));
            for (const BadJoin& b : badJoins_) {
                const int x = ox + int((b.tx - crop_.left) * ts), y = oy + int((b.ty - crop_.top) * ts), s = int(ts);
                c.fill(b.down ? draw::Rect{x, y + s - w / 2, x + s, y + s - w / 2 + w} : draw::Rect{x + s - w / 2, y, x + s - w / 2 + w, y + s}, kMarkOrange);
            }
        }
        for (const Place& p : places_)  // (the slots with a NULL half: red frames while the reference covers their black)
            if (t && refShown && !refAlone && frames_ && p.piece >= 0 && p.piece < int(t->t.pieces.size()) && isomrules::anyNull(t->t.pieces[size_t(p.piece)]))
                c.frame(rectOf(p), 0x4650E6, scale(2));
        for (const Place& p : places_)  // (the hovered rect's places, over the reference too)
            if (frames_ && hover_ >= 0 && p.piece == hover_ && p.piece != target_) c.frame(rectOf(p), kBorderHot, scale(1));  // (not the selected one: its blue frame)
        if (t && !refAlone && frames_)
            for (const Place& p : places_)  // (a borrowed rect: the game's own tiles, a blue frame)
                if (p.piece >= 0 && p.piece < int(t->t.pieces.size()) && stardraft::terrainrules::stateOf(t->t.pieces[size_t(p.piece)]) == isomrules::PieceState::Borrowed)
                    c.frame(rectOf(p), kBorrowed, scale(1));
        if (const int b = brushValue(); t && b >= 0 && hover_ >= 0 && !painting_ && !refAlone)  // (the brush, as it would sit in the slot under the mouse)
            for (const Place& p : places_)
                if (p.piece == hover_) {
                    if (wide_) {
                        drawTile(c, uint16_t(b), halfOf(rectOf(p), 0));
                        if ((b & 15) < 15) drawTile(c, uint16_t(b + 1), halfOf(rectOf(p), 1));
                    } else {
                        drawTile(c, uint16_t(b), halfOf(rectOf(p), hoverHalf_));
                    }
                    c.frame(wide_ ? rectOf(p) : halfOf(rectOf(p), hoverHalf_), 0xFFFFFF, scale(1));
                }
        if (t && palHover_ >= 0 && (!wide_ || ((palHover_ & 15) < 15 && tileset_.megatileFor(uint16_t(palHover_ + 1)) > 0)) && brushValue() < 0 && slotKeys_ &&
            target_ >= 0 && !refAlone)  // (a selected slot: what a click in the Tiles puts in, in it: the pair, or (single) the tile in its half)
            for (const Place& p : places_)
                if (p.piece == target_) {
                    if (!wide_) {
                        drawTile(c, uint16_t(palHover_), halfOf(rectOf(p), targetHalf_));
                        continue;
                    }
                    drawTile(c, uint16_t(palHover_), halfOf(rectOf(p), 0));
                    drawTile(c, uint16_t(palHover_ + 1), halfOf(rectOf(p), 1));
                }
        if (t)
            for (const Place& p : places_)  // (the rect under the mouse in the Rects column: its places)
            if (listHover_ >= 0 && p.piece >= 0 && p.piece < int(t->t.pieces.size()) && t->t.pieces[size_t(p.piece)][0] == listHover_) c.frame(rectOf(p), 0xFFFFFF, scale(2));
        if (t && matchMode_ && !refAlone) {  // (Rectangle match: where the selected template tiles (blue) and the one under the mouse (white) are on the canvas)
            auto mark = [&](const MatchCell& m, draw::Color col) {
                for (const MatchTarget& x : m.targets)
                    if (const int pi = matchPiece(x.g, x.k); pi >= 0)
                        for (const Place& p : places_)
                            if (p.piece == pi) c.frame(halfOf(rectOf(p), x.h), col, scale(2));
            };
            for (const MatchCell& m : matchCells_) {
                if (matchSelOn_ && matchInSel(m.row, m.col)) mark(m, kAccent);
                if (matchHoverTmpl_ >= 0 && m.v == uint16_t(matchHoverTmpl_)) mark(m, 0xFFFFFF);
            }
        }
        if (hoverPlace_ >= 0 && hoverPlace_ < int(places_.size()) && brushValue() < 0 && !refAlone &&
            (places_[size_t(hoverPlace_)].piece != target_ || (!wide_ && hoverHalf_ != targetHalf_))) {  // (the cursor: the slot under the mouse; pair mode 2x1; the selected one: its blue frame only)
            const draw::Rect r = rectOf(places_[size_t(hoverPlace_)]);
            c.frame(wide_ ? r : halfOf(r, hoverHalf_), 0xFFFFFF, scale(1));
        }
        for (const Place& p : places_)
            if (p.piece == target_ && target_ >= 0 && (!slotKeys_ || blinkOn_)) c.frame(wide_ ? rectOf(p) : halfOf(rectOf(p), targetHalf_), kAccent, scale(1));
        if (tileIds_ && ids_.size() == size_t(crop_.width()) * size_t(crop_.height())) {  // (the tile IDs: group over subtile)
            const draw::Font of = c.setFont(c.font({draw::Face::Ui, -(shellUiFontLfHeight() * 3 / 4)}));
            auto label = [&](size_t i) {
                const int x = ox + int(float(i % size_t(crop_.width())) * ts), y = oy + int(float(i / size_t(crop_.width())) * ts);
                const draw::Rect r{x, y, x + int(ts), y + int(ts)};
                const uint16_t v = ids_[i];
                c.fill({r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}, 0x000000, 150);
                if (v == kNullId) return c.text(r, L"NULL", kHole, draw::kCenter | draw::kMiddle);
                const int mid = (r.top + r.bottom) / 2;
                c.text({r.left, r.top, r.right, mid + scale(2)}, std::to_wstring(v >> 4), 0xFFFFFF, draw::kCenter | draw::kBottom);
                c.text({r.left, mid - scale(2), r.right, r.bottom}, L"." + std::to_wstring(v & 15), 0xFFFFFF, draw::kCenter);
            };
            if (tileIds_ == 2)
                for (size_t i = 0; i < ids_.size(); ++i) label(i);
            c.setFont(of);
            if (tileIds_ == 1 && idHover_ >= 0 && size_t(idHover_) < ids_.size()) {  // (on hover: a tag in the UI's large text over the tile)
                const size_t i = size_t(idHover_);
                const int x = ox + int(float(i % size_t(crop_.width())) * ts), y = oy + int(float(i / size_t(crop_.width())) * ts);
                const uint16_t v = ids_[i];
                const std::wstring text = v == kNullId ? std::wstring(L"NULL") : std::to_wstring(v >> 4) + L"." + std::to_wstring(v & 15);
                const draw::Font big = c.setFont(c.font(kitpaint::titleFontDesc()));
                const int tw = c.measure(text) + scale(16), th = scale(30), cx = x + int(ts) / 2;
                int ty = y - th - scale(4);
                if (ty < puzzle_.top) ty = y + int(ts) + scale(4);
                const draw::Rect box{std::clamp(cx - tw / 2, puzzle_.left, std::max(puzzle_.left, puzzle_.right - tw)), ty, 0, ty + th};
                const draw::Rect tag{box.left, box.top, box.left + tw, box.bottom};
                draw::Rect cur{x, y, x + int(ts), y + int(ts)};  // (pair mode: the rect's two tiles)
                if (wide_) {
                    const int tx = crop_.left + int(i % size_t(crop_.width())), ty0 = crop_.top + int(i / size_t(crop_.width()));
                    for (const Place& p : places_)
                        if (p.ty == ty0 && (tx == p.tx || tx == p.tx + 1)) { cur = rectOf(p); break; }
                }
                c.frame(cur, 0xFFFFFF, scale(1));
                c.fill(tag, 0x000000, 210);
                c.frame(tag, kBorder, scale(1));
                c.text(tag, text, v == kNullId ? kHole : 0xFFFFFF, draw::kCenter | draw::kMiddle);
                c.setFont(big);
            }
        }
        c.popClip();
    } else if (puzzle_.width() > 0 && !loading_ && !building_) {
        c.text(puzzle_, t ? L"No terrain canvas (mod data missing)" : L"Select a terrain", kDim, draw::kCenter | draw::kMiddle);
    }
    // (the tileset loading or the example rendering, after a moment: a bar and what goes on, in the middle)
    if (puzzle_.width() > 0 && (loading_ || building_) && (!picture_ || std::chrono::steady_clock::now() - busySince_ > std::chrono::milliseconds(300))) {
        const int bw = std::min(scale(440), puzzle_.width() - 2 * pad), bh = scale(12), mx = (puzzle_.left + puzzle_.right) / 2, my = (puzzle_.top + puzzle_.bottom) / 2;
        const draw::Rect panel{mx - bw / 2 - pad, my - scale(26), mx + bw / 2 + pad, my + scale(34)};
        if (picture_) c.fill(panel, kPanel, 230), c.frame(panel, kBorder, scale(1));
        const draw::Rect bar{mx - bw / 2, my - bh / 2 - scale(8), mx + bw / 2, my + bh / 2 - scale(8)};
        c.fill(bar, kBorder);
        const int done = progDone_, total = progTotal_;
        // (one bar for the whole render: each step its part, so it only goes on: paint 0-5 %, the spot search 5-85 % (round r
        // the half of what is left: the rounds' number is not known), the reference 85-95 %, the picture 95-100 %)
        float part = 0;
        switch (int(progStep_)) {
        case kStepPaint: part = 0.02f; break;
        case kStepSearch: {
            const int r = std::max(1, int(progRound_));
            const float from = 1.0f - std::pow(0.5f, float(r - 1)), to = 1.0f - std::pow(0.5f, float(r));
            part = 0.05f + 0.80f * (from + (to - from) * (total > 0 ? float(std::min(done, total)) / float(total) : 0.0f));
            break;
        }
        case kStepReference: part = 0.90f; break;
        default: part = 0.97f; break;
        }
        if (!loading_) c.fill({bar.left, bar.top, bar.left + int(float(bar.width()) * part), bar.bottom}, kAccent);
        else {  // (no count: a block that goes across)
            const int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - busySince_).count());
            const int w = bw / 4, x = bar.left + (ms / 4) % (bw + w) - w;
            c.fill({std::max(bar.left, x), bar.top, std::min(bar.right, x + w), bar.bottom}, kAccent);
        }
        std::wstring label;
        switch (loading_ ? -1 : int(progStep_)) {
        case -1: label = L"Loading tileset: CV5, VX4EX, VR4, terrain rules"; break;
        case kStepPaint: label = L"ISOM paint: terrain canvas"; break;
        case kStepSearch:
            label = L"Spot search: round " + std::to_wstring(int(progRound_)) + L" \x00b7 spot " + std::to_wstring(done) + L"/" + std::to_wstring(total) +
                    L" \x00b7 rects not on canvas";
            break;
        case kStepReference: label = L"ISOM paint: reference"; break;
        default: label = L"Render: TILE to bitmap"; break;
        }
        c.text({puzzle_.left + pad, bar.bottom + scale(6), puzzle_.right - pad, bar.bottom + scale(28)}, label, kDim, draw::kCenter | draw::kMiddle | draw::kEllipsis);
    }
    // The checklist (the Rects column): every rect of the template by its role, the template's tiles, the custom tiles,
    // its state; the target's row marked. The column names on top.
    if (check_.width() > 0) {
        c.fill(check_, kPanel);
        const std::vector<CheckRow> rows = checkRows();
        const std::set<uint16_t> differing = differingRects();
        const int rh = scale(kCheckRow), th = scale(24), head = scale(kCheckHead);
        const int total = int(rows.size()) * rh;
        checkScroll_ = std::clamp(checkScroll_, 0, std::max(0, total - (check_.height() - head)));
        const int x0 = check_.left + pad, xt = x0 + scale(110), xc = xt + 2 * th + scale(16);
        c.text({x0, check_.top, xt, check_.top + head}, L"Role", kDim, draw::kMiddle);
        c.text({xt, check_.top, xt + 2 * th + scale(16), check_.top + head}, L"Template", kDim, draw::kMiddle);
        c.text({xc, check_.top, check_.right - pad, check_.top + head}, L"Custom", kDim, draw::kMiddle);
        c.fill({check_.left, check_.top + head - 1, check_.right, check_.top + head}, kBorder);
        c.pushClip({check_.left, check_.top + head, check_.right, check_.bottom});
        for (size_t i = 0; i < rows.size(); ++i) {
            const int y = check_.top + head + int(i) * rh - checkScroll_;
            if (y + rh < check_.top + head || y > check_.bottom) continue;
            const CheckRow& row = rows[i];
            const bool isTarget = t && target_ >= 0 && row.piece >= 0 && t->t.pieces[size_t(target_)][0] == row.group;
            // (the target's row: the target (a variant too), with the tile under the mouse in the Tiles in it)
            const stardraft::TerrainPiece rowPiece = isTarget ? shownPiece(target_) : t && row.piece >= 0 && row.piece < int(t->t.pieces.size()) ? t->t.pieces[size_t(row.piece)] : stardraft::TerrainPiece{};
            const stardraft::TerrainPiece* p = t && row.piece >= 0 && row.piece < int(t->t.pieces.size()) ? &rowPiece : nullptr;
            const isomrules::PieceState st = p ? stardraft::terrainrules::stateOf(*p) : isomrules::PieceState::Null;
            if (isTarget) c.fill({check_.left, y, check_.right - 1, y + rh}, kSel);
            else if (int(i) == checkHover_ || (t && hoverPiece() >= 0 && t->t.pieces[size_t(hoverPiece())][0] == row.group))
                c.fill({check_.left, y, check_.right - 1, y + rh}, kCtlHot);  // (the row under the mouse, or the rect under it in the example)
            const bool shown = visibleGroups_.count(row.group) > 0 || std_ >= 0;
            c.text({x0, y, xt - scale(4), y + rh}, isomrules::titleCase(row.role), isTarget ? kAccent : shown ? kText : kDim, draw::kMiddle | draw::kEllipsis);
            const int ty = y + (rh - th) / 2;
            drawTemplate(c, row.group, {xt, ty, xt + th, ty + th}, {xt + th, ty, xt + 2 * th, ty + th});
            c.frame({xt, ty, xt + 2 * th, ty + th}, kBorder, scale(1));
            if (t) {
                drawTile(c, p ? (*p)[1] : 0, {xc, ty, xc + th, ty + th});
                drawTile(c, p ? (*p)[2] : 0, {xc + th, ty, xc + 2 * th, ty + th});
                if (isTarget && slotKeys_ && blinkOn_)  // (the selected slot: its blinking frame, as on the canvas)
                    c.frame(wide_ ? draw::Rect{xc, ty, xc + 2 * th, ty + th} : targetHalf_ ? draw::Rect{xc + th, ty, xc + 2 * th, ty + th} : draw::Rect{xc, ty, xc + th, ty + th}, kAccent, scale(2));
                // (the state by the frame: custom gray, borrowed its color, NULL or a NULL half red; a variant that differs
                // (Unpaired) orange, as its text was)
                const bool differs = differing.count(row.group) > 0 && (st == isomrules::PieceState::Own || st == isomrules::PieceState::Borrowed);
                c.frame({xc, ty, xc + 2 * th, ty + th},
                        differs ? draw::Color(0x50AAF0) : st == isomrules::PieceState::Own ? kBorder : st == isomrules::PieceState::Borrowed ? kBorrowed : kHole, scale(1));
                if (row.more > 0)  // (its variants: how many pieces the rect has)
                    c.text({xc + 2 * th + scale(6), y, check_.right - scale(4), y + rh}, L"\x00d7" + std::to_wstring(row.more + 1), kDim, draw::kMiddle);
            }
        }
        c.popClip();
    }
    // The target's strip: the game's tiles of its rect (the groups the mod's tiles stand in for) beside its own, large.
    c.fill({strip_.left, strip_.top, strip_.right, strip_.top + 1}, kBorder);
    c.fill({refRow_.left, refRow_.top, refRow_.right, refRow_.top + 1}, kBorder);
    variantChips_.clear();
    if (strip_.width() > 0 && t && target_ >= 0 && target_ < int(t->t.pieces.size())) {
        const std::array<uint16_t, 3> q = shownPiece(target_);  // (with the tile under the mouse in the Tiles)
        const int T = scale(44), y0 = strip_.top + pad + scale(16);
        int x = strip_.left + pad;
        auto half = [](uint16_t v) { return isomrules::nullHalf(v) ? std::wstring(L"NULL") : std::to_wstring(v >> 4) + L"." + std::to_wstring(v & 15); };
        c.text({x, strip_.top + pad, x + scale(104), y0}, isomrules::titleCase(roleOf(q[0])), kText, draw::kMiddle | draw::kEllipsis);
        if (roleOf(q[0]) != L"rect " + std::to_wstring(q[0])) c.text({x, y0, x + scale(104), y0 + scale(20)}, L"Rect " + std::to_wstring(q[0]), kFaint, draw::kMiddle);
        c.text({x, y0 + scale(20), x + scale(104), y0 + scale(40)}, half(q[1]) + L"  " + half(q[2]), kDim, draw::kMiddle);
        c.text({x + scale(112), strip_.top + pad, x + scale(112) + 2 * T, y0}, L"Template", kDim, draw::kMiddle);
        c.text({x + scale(112) + 2 * T + scale(24), strip_.top + pad, strip_.right - pad, y0}, L"Custom", kDim, draw::kMiddle);
        x += scale(112);
        drawTemplate(c, q[0], {x, y0, x + T, y0 + T}, {x + T, y0, x + 2 * T, y0 + T});
        c.frame({x, y0, x + 2 * T, y0 + T}, kBorder, scale(1));
        c.text({x + 2 * T, y0, x + 2 * T + scale(24), y0 + T}, L"\x2192", kDim, draw::kCenter | draw::kMiddle);
        x += 2 * T + scale(24);
        drawTile(c, q[1], {x, y0, x + T, y0 + T}), drawTile(c, q[2], {x + T, y0, x + 2 * T, y0 + T});
        if (heights_) paintTileHeights(c, q[1], {x, y0, x + T, y0 + T}), paintTileHeights(c, q[2], {x + T, y0, x + 2 * T, y0 + T});
        c.frame({x, y0, x + 2 * T, y0 + T}, kAccent, scale(1));
        if (!wide_) c.frame(targetHalf_ ? draw::Rect{x + T, y0, x + 2 * T, y0 + T} : draw::Rect{x, y0, x + T, y0 + T}, kAccent, scale(2));
        x += 2 * T + scale(16);
        if (const std::vector<int> vs = variantsOf(target_); vs.size() >= 2 && x + scale(40) <= strip_.right - pad) {  // (the rect's variants: a click shows one)
            const auto& why = variantIssues();
            const int differ = int(std::count_if(vs.begin(), vs.end(), [&](int k) { return why.count(k) > 0; }));
            const draw::Color kDiffer = 0x50AAF0;  // (COLORREF: the Draft orange)
            const bool checked = variantChecked_.count(t->t.pieces[size_t(target_)][0]) > 0;
            c.text({x, strip_.top + pad, strip_.right - pad, y0}, L"Variants " + std::to_wstring(vs.size()) + (differ ? L"  \x00b7  " + std::to_wstring(differ) + L" unpaired" : checked ? L"" : L"  \x00b7  not on the canvas"),
                   differ ? kDiffer : kDim, draw::kMiddle | draw::kEllipsis);
            const int ch = (T - scale(4)) / 2, cw = 2 * ch, gap = scale(4), cols = (strip_.right - pad - x + gap) / (cw + gap);
            for (size_t i = 0; i < vs.size() && int(i) < 2 * cols; ++i) {
                const int k = vs[i];
                const auto& v = t->t.pieces[size_t(k)];
                const int cx = x + int(i) % cols * (cw + gap), cy = y0 + int(i) / cols * (ch + gap);
                const draw::Rect r{cx, cy, cx + cw, cy + ch};
                if (int(i) == 2 * cols - 1 && int(vs.size()) > 2 * cols) {  // (more than fit: how many more)
                    c.text(r, L"+" + std::to_wstring(vs.size() - i), kDim, draw::kCenter | draw::kMiddle);
                    break;
                }
                drawTile(c, v[1], {r.left, r.top, r.left + ch, r.bottom}), drawTile(c, v[2], {r.left + ch, r.top, r.right, r.bottom});
                if (heights_) paintTileHeights(c, v[1], {r.left, r.top, r.left + ch, r.bottom}), paintTileHeights(c, v[2], {r.left + ch, r.top, r.right, r.bottom});
                c.frame(r, k == target_ ? kAccent : why.count(k) ? kDiffer : kBorder, scale(k == target_ || why.count(k) ? 2 : 1));
                variantChips_.push_back({r, k});
            }
        }
    } else if (strip_.width() > 0) {
        c.text({strip_.left + pad, strip_.top, strip_.left + scale(300), strip_.bottom}, L"Select a rect: template vs custom tiles", kDim, draw::kMiddle);
    }
    paintMinimap(c);
    // The palette (the Tiles column): a tile group a row, its 16 subtiles; the target's tiles framed.
    if (palette_.width() <= 0) return;
    c.fill(palette_, kPanel);
    const int cell = palCell(), x0 = palLeft();
    const int rows = palRowCount();
    if (!palMine_) {  // (the pictures of 64 groups each: only those near the view stay, about 4 MB each)
        const int first = palScroll_ / std::max(1, cell) / 64, last = (palScroll_ + palette_.height()) / std::max(1, cell) / 64;
        for (auto it = pal_.begin(); it != pal_.end();)
            it = it->first < first - 1 || it->first > last + 1 ? pal_.erase(it) : std::next(it);
    }
    if (rowPics_.size() > 300) rowPics_.clear();
    if (const int total = rows * cell, page = palette_.height(); total != palTotal_ || page != palPage_) palBar_.setRange(total, page), palTotal_ = total, palPage_ = page;
    palBar_.setPos(palScroll_);
    c.pushClip(palette_);
    const int gridR = palX(16);
    c.fill({x0, palette_.top, gridR + 1, std::min(palette_.bottom, palette_.top + rows * cell - palScroll_ + 1)}, kBorder);  // (the grid's lines)
    auto tileAt = [&](int sub, int y) { return draw::Rect{palX(sub) + 1, y + 1, palX(sub) + cell, y + cell}; };  // (a cell inside its lines)
    for (int i = std::max(0, palScroll_ / cell); i < rows && (i * cell - palScroll_) < palette_.height(); ++i) {
        const int g = palGroupAt(i);
        if (g < 0) continue;
        const int y = palette_.top + i * cell - palScroll_;
        const bool mine = myRows_.count(g) > 0;  // (a row of the terrain's own tiles: marked)
        if (matchMode_)
            if (terrain() && matchTs_ && searched_.count(g)) c.fill({x0 - scale(4), y + 1, x0 - scale(1), y + cell}, draw::Color(searchSpace() ? 0xD8D8D8 : 0x808080));  // (the rows searched: a bar, light when set by the user)
        if (mine) c.fill({palette_.left + 1, y, palette_.left + scale(4), y + cell}, kAccent);
        if (palMine_ || g % 4 == 0 || mine) c.text({palette_.left + scale(4), y, x0 - scale(6), y + cell}, std::to_wstring(g), mine ? kAccent : kDim, draw::kMiddle | draw::kRight);
        if (!palMine_) {
            const int chunk = g / 64;
            auto& b = pal_[chunk];
            if (!b) {
                std::vector<uint16_t> tiles;
                for (int k = chunk * 64; k < chunk * 64 + 64; ++k)
                    for (int s = 0; s < 16; ++s) tiles.push_back(k < int(tileset_.groups.size()) && tileset_.megatileFor(uint16_t(k << 4 | s)) > 0 ? uint16_t(k << 4 | s) : 0);
                b = isomrules::tilesBitmap(tileset_, tiles, 16, 64);
            }
            if (b)
                for (int k = 0; k < 16; ++k) c.bitmap(*b, {k * 32, (g % 64) * 32, k * 32 + 32, (g % 64) * 32 + 32}, tileAt(k, y));
        } else {
            auto& b = rowPics_[g];
            if (!b) {
                std::vector<uint16_t> tiles;
                for (int s = 0; s < 16; ++s) tiles.push_back(tileset_.megatileFor(uint16_t(g << 4 | s)) > 0 ? uint16_t(g << 4 | s) : 0);
                b = isomrules::tilesBitmap(tileset_, tiles, 16, 1);
            }
            if (b)
                for (int k = 0; k < 16; ++k) c.bitmap(*b, {k * 32, 0, k * 32 + 32, 32}, tileAt(k, y));
        }
        if (heights_)  // (the height overlay (Ctrl+E) over the Tiles too)
            for (int k = 0; k < 16; ++k)
                if (tileset_.megatileFor(uint16_t(g << 4 | k)) > 0) paintTileHeights(c, uint16_t(g << 4 | k), tileAt(k, y));
    }
    if (matchMode_ && (ovMine_ || ovSugg_ || ovOthers_)) {  // (the Overlays: marks on the mod tiles)
        std::set<uint16_t> mine, others, sugg;
        if (const auto* r = rulesOrNull())
            for (size_t i = 0; i < r->terrains.size(); ++i)
                for (const auto& q : r->terrains[i].t.pieces)
                    for (int h = 1; h <= 2; ++h)
                        if (!isomrules::nullHalf(q[size_t(h)])) (int(i) == sel_ ? mine : others).insert(q[size_t(h)]);
        std::set<uint16_t> sure;
        for (const auto& [k, sg] : sugg_) sugg.insert(sg.mod), sg.confidence >= kSure ? void(sure.insert(sg.mod)) : void();
        for (int i = std::max(0, palScroll_ / cell); i < rows && (i * cell - palScroll_) < palette_.height(); ++i) {
            const int g = palGroupAt(i);
            if (g < 0) continue;
            const int y = palette_.top + i * cell - palScroll_;
            for (int k = 0; k < 16; ++k) {
                const uint16_t v = uint16_t(g << 4 | k);
                const draw::Rect r = tileAt(k, y);
                const int px = markPixel(r.width());
                if (ovOthers_ && others.count(v)) pixelMark(c, r.left, r.top, px, Mark::Cross, kMarkGray);  // (other terrains': a cross, top left)
                if (ovMine_ && mine.count(v)) pixelMark(c, r.right - 7 * px, r.top, px, Mark::Check, kMarkGreen);  // (as Template tiles: a check, top right)
                if (ovSugg_ && sugg.count(v))  // (as Template tiles: a dot (sure) or a ring, bottom right)
                    pixelMark(c, r.right - 7 * px, r.bottom - 7 * px, px, sure.count(v) ? Mark::Dot : Mark::Ring, kMarkAmber);
            }
        }
    }
    for (int k = 0; k <= 16; k += 2) c.fill({palX(k), palette_.top, palX(k) + 1, std::min(palette_.bottom, palette_.top + rows * cell - palScroll_ + 1)}, kBorderHot);
    auto rowY = [&](int g) { const int i = palIndexOf(g); return i < 0 ? INT_MIN : palette_.top + i * cell - palScroll_; };
    if (t && target_ >= 0 && target_ < int(t->t.pieces.size()))
        for (int half = 1; half <= 2; ++half) {  // (pair mode: one 2x1 frame, the pair of the left tile (else of the right))
            const auto& q = t->t.pieces[size_t(target_)];
            if (wide_ && half == 2 && !isomrules::nullHalf(q[1])) break;
            const uint16_t v = wide_ ? uint16_t(q[size_t(half)] & ~1) : q[size_t(half)];
            if (isomrules::nullHalf(q[size_t(half)]) || rowY(v >> 4) == INT_MIN) continue;
            const int y = rowY(v >> 4), x = palX(v & 15);
            c.frame({x, y, x + (wide_ ? 2 : 1) * cell + 1, y + cell + 1}, kAccent, scale(2));
            if (wide_) break;
        }
    if (palHover_ >= 0 && rowY(palHover_ >> 4) != INT_MIN) {  // (what a click picks: 1 or 2 tiles)
        const int y = rowY(palHover_ >> 4), x = palX(palHover_ & 15);
        c.frame({x, y, x + (wide_ && (palHover_ & 15) < 15 ? 2 : 1) * cell + 1, y + cell + 1}, 0xFFFFFF, scale(1));
    }
    if (brush_ >= 0 && rowY(brush_ >> 4) != INT_MIN) {  // (the brush)
        const int v = brushValue(), y = rowY(v >> 4), x = palX(v & 15);
        c.frame({x - scale(1), y - scale(1), x + (wide_ ? 2 : 1) * cell + 1 + scale(1), y + cell + 1 + scale(1)}, 0x30C8FF, scale(3));
    }
    if (jump_ >= 0 && rowY(jump_ >> 4) != INT_MIN && (!matchMode_ || jumpRow_)) {  // (the row or the tile that was asked for)
        const int y = rowY(jump_ >> 4);
        const int x = jumpRow_ ? x0 : palX(wide_ ? jump_ & 14 : jump_ & 15), w = jumpRow_ ? palX(15) + cell - x0 : (wide_ ? 2 : 1) * cell;
        c.frame({x - 1, y - 1, x + w + 1, y + cell + 1}, 0xFFFFFF, scale(2));  // (white: the brush's frame is yellow)
    }
    c.popClip();
}
