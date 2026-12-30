// The Mod terrain mapper (views_isom_rules.inc): the mouse, the keys and the tooltips, and the program's one view of it.

bool IsomRulesView::mouse(const draw::MouseEvent& e) {
    const auto* t = terrain();
    const int cell = palCell(), x0 = palLeft();
    // (Rectangle match, Tiles: the selected block's shape follows the mouse; a click stamps it there)
    // (Rectangle match, Mod tiles: a click or a drag selects a block there; Ctrl+click picks the tiles under the mouse for
    // the template block selected, its shape shown there while Ctrl is down)
    if (matchMode_ && t) {
        const bool ctrl = (e.mods & (draw::kCtrl | draw::kSuper)) != 0;
        int hr = -1, hc = -1;
        if (palette_.contains(e.pt) && e.pt.x >= x0) {
            hr = (e.pt.y - palette_.top + palScroll_) / std::max(1, cell), hc = std::min(15, (e.pt.x - x0) / std::max(1, cell));
            if (hr >= palRowCount()) hr = hc = -1;
        }
        const bool shift = (e.mods & draw::kShift) != 0;
        matchHoverAt_ = e.pt;
        if (hr != matchHoverRow_ || hc != matchHoverCol_ || ctrl != matchCtrl_ || shift != matchShift_) matchHoverRow_ = hr, matchHoverCol_ = hc, matchCtrl_ = ctrl, matchShift_ = shift, invalidate();
        if (modDrag_) {
            if (e.kind == draw::MouseKind::Move && hr >= 0) modG1_ = palGroupAt(hr), modC1_ = hc, invalidate();
            if (e.kind == draw::MouseKind::Up) {
                modDrag_ = false;
                if (host()) host()->capture(*this, false);
            }
            if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Up) return true;
        }
        if (hr >= 0 && e.kind == draw::MouseKind::Down && e.button == 1) {  // (right-click > Accept: as Ctrl+click)
            // (the rows: the selected block's when the click is in it, else the clicked one)
            std::set<int> rows;
            if (modShown() && hr >= modTop() && hr < modTop() + modRows())
                for (int r = modTop(); r < modTop() + modRows(); ++r) rows.insert(palGroupAt(r));
            else rows.insert(palGroupAt(hr));
            rows.erase(-1);
            const auto* t = terrain();
            if (!t) return true;
            std::set<int>& space = searchSpace_[t->t.id];
            const bool someIn = std::any_of(rows.begin(), rows.end(), [&](int g) { return space.count(g) > 0; });
            std::vector<std::wstring> items;
            std::vector<int> act;
            if (matchSelOn_) items.push_back(matchSelCols() * matchSelRows() == 1 ? L"Accept for selected tile" : L"Accept for selected tiles"), act.push_back(0), items.push_back(L"Accept with mirror"), act.push_back(4), items.push_back(L"Accept and fill"), act.push_back(5);
            items.push_back(rows.size() == 1 ? L"Add row to search space" : L"Add " + std::to_wstring(rows.size()) + L" rows to search space"), act.push_back(1);
            if (someIn) items.push_back(rows.size() == 1 ? L"Remove row from search space" : L"Remove rows from search space"), act.push_back(2);
            if (!space.empty()) items.push_back(L"Clear search space"), act.push_back(3);
            const int pick = shellContextMenuAt(*this, e.pt, items);
            if (pick <= 0 || pick > int(act.size())) return true;
            switch (act[size_t(pick - 1)]) {
            case 0: matchStamp(hr, hc); break;
            case 4: matchMirror(stampPuts(hr, hc), Mirror::Clicked); break;
            case 5: matchStamp(hr, hc, true); break;
            case 1: space.insert(rows.begin(), rows.end()); break;
            case 2: for (int g : rows) space.erase(g); break;
            case 3: space.clear(); break;
            }
            if (const int a = act[size_t(pick - 1)]; a >= 1 && a <= 3) {
                updateSuggestions();
                setMessage(space.empty() ? L"Search space: around the matches" : L"Search space: " + std::to_wstring(space.size()) + (space.size() == 1 ? L" row" : L" rows") + suggestionHint());
                invalidate();
            }
            return true;
        }
        // (a double-click on the tile the first click selected: as Ctrl+click, match; the first click's selection goes)
        if (hr >= 0 && e.kind == draw::MouseKind::DoubleClick && e.button == 0 && matchSelOn_ && modSelOn_ && palGroupAt(hr) == modG0_ && hc == modC0_) {
            if (modDrag_ && host()) host()->capture(*this, false);
            modDrag_ = false, modSelOn_ = false;
            return matchStamp(hr, hc, (e.mods & draw::kShift) != 0), true;
        }
        if (hr >= 0 && (e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {  // (another double-click: a click)
            if (ctrl) return matchStamp(hr, hc, (e.mods & draw::kShift) != 0), true;  // (Shift: with the fill)
            modSelOn_ = true, modDrag_ = true, modG0_ = modG1_ = palGroupAt(hr), modC0_ = modC1_ = hc;
            if (host()) host()->capture(*this, true);
            invalidate();
            return true;
        }
    }
    if (matchDrag_) {  // (the grid's drag: the block from its first tile to the one under the mouse)
        int row = 0, col = 0;
        if (e.kind == draw::MouseKind::Move && matchPlaceAt(e.pt, row, col)) matchSelectBlock(matchRow0_, matchCol0_, row, col);
        if (e.kind == draw::MouseKind::Up) {
            matchDrag_ = false;
            if (host()) host()->capture(*this, false);
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Up) return true;
    }
    if (matchMode_ && e.kind == draw::MouseKind::Move) {  // (the template tile under the mouse: its mod tiles framed in Mod tiles)
        const int ci = matchArea_.contains(e.pt) ? matchCellAt(e.pt) : -1;
        if (const int v = ci < 0 ? -1 : int(matchCells_[size_t(ci)].v); v != matchHoverTmpl_) matchHoverTmpl_ = v, invalidate();
    }
    if (matchMode_ && (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave)) {  // (the choice under the mouse: shown large)
        int h = -1;
        if (e.kind == draw::MouseKind::Move && cmp_.contains(e.pt))
            for (const auto& [r, k] : choiceRects_)
                if (r.contains(e.pt)) h = k;
        if (h != choiceHover_) choiceHover_ = h, invalidate();
    }
    if (matchMode_ && e.kind == draw::MouseKind::Down && e.button == 0 && cmp_.contains(e.pt))  // (the compare pane: a choice put in)
        for (const auto& [r, k] : choiceRects_)
            if (r.contains(e.pt)) return acceptChoice(k), true;
    // (Rectangle match: its grid has the canvas's place; a drag begun elsewhere (the minimap, a column edge, painting)
    // still ends here)
    if (matchMode_ && t && matchArea_.contains(e.pt) && !mmDrag_ && dragEdge_ < 0 && !painting_ && (e.kind != draw::MouseKind::Down || edgeAt(e.pt) < 0)) {
        if (e.kind == draw::MouseKind::Wheel) {
            matchScroll_ = std::clamp(matchScroll_ - int(draw::wheelDistance(e, float(scale(60)))), 0, std::max(0, matchTotal_ - matchArea_.height()));
            matchLayout();  // (the tile under the mouse is another now)
            const int ci = matchCellAt(e.pt);
            matchHoverTmpl_ = ci < 0 ? -1 : int(matchCells_[size_t(ci)].v);
            invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) {  // (right-click: Accept the suggestions; a tile outside the block selects it first)
            int row = 0, col = 0;
            if (!matchPlaceAt(e.pt, row, col)) return true;
            if (!matchInSel(row, col)) matchSelectBlock(row, col, row, col);
            const bool one = matchSelCols() * matchSelRows() == 1;
            bool open = false, mapped = false;  // (in the block: a suggestion to accept, a matched tile)
            for (const MatchCell& m : matchCells_)
                if (matchInSel(m.row, m.col)) (matchAny(m) ? mapped : open) |= matchAny(m) || sugg_.count(m.v) > 0;
            std::vector<std::wstring> items;
            std::vector<std::function<void()>> run;
            auto item = [&](const wchar_t* label, std::function<void()> f) { items.push_back(label), run.push_back(std::move(f)); };
            if (open) {
                item(one ? L"Accept" : L"Accept selected", [this] { acceptSuggestions(false); });
                item(L"Accept with mirror", [this] { matchMirror(mirrorSource()); });
                item(L"Accept and fill", [this] { acceptSuggestions(false, false, true); });
            }
            if (mapped) {
                if (!open) item(L"Match mirror", [this] { matchMirror(mirrorSource()); });
                item(L"Fill rect, variants and mirror", [this] { fillSelected(); });
            }
            if (const std::vector<int> pieces = selectedPieces(); !pieces.empty()) {
                const bool detailed = isDetailed(pieces);
                item(detailed ? L"Mark as common" : L"Mark as detailed", [this, pieces, detailed] { markDetailed(pieces, !detailed); });
            }
            item(L"Keep original", [this] { keepOriginal(); });
            if (mapped) item(L"Clear mapping", [this] { matchClear(); });
            if (const int pick = shellContextMenuAt(*this, e.pt, items); pick > 0 && pick <= int(run.size())) run[size_t(pick - 1)]();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0) {  // (a tile: selected; a drag: the block)
            int row = 0, col = 0;
            if ((e.mods & (draw::kCtrl | draw::kSuper)) && modShown() && matchPlaceAt(e.pt, row, col)) {  // (Ctrl+click: the Mod tiles block selected, picked for the template block of its shape here)
                if (wide_ && modCols() % 2 == 0 && modLeft() % 2 == 0 && rectRow(row) && packedAt(modTop(), modLeft()))  // (pairs of a packed set: whole rects)
                    matchSelectBlock(row, col, std::min(int(matchRows_.size()), row + 2 * modRows()) - 1, std::min(15, col + modCols() / 2 - 1));
                else matchSelectBlock(row, col, row + modRows() - 1, std::min(15, col + modCols() - 1));
                matchStamp(modTop(), modLeft(), (e.mods & draw::kShift) != 0);
                return true;
            }
            if (matchPlaceAt(e.pt, row, col)) {
                matchSelectBlock(row, col, row, col), matchDrag_ = true;
                if (host()) host()->capture(*this, true);
                if (const int ci = matchCellAt(e.pt); ci >= 0 && !matchCells_[size_t(ci)].targets.empty()) {  // (a mapped tile: its mod tile in view in Tiles, framed)
                    if (const uint16_t v = matchTile(matchCells_[size_t(ci)].targets.front()); !isomrules::nullHalf(v)) showRow(v >> 4, v);
                    else revealShown();  // (its suggestion)
                }
            }
            return true;
        }
        if (e.kind == draw::MouseKind::Move) {  // (no canvas place under the mouse: the canvas is not shown)
            if (hover_ >= 0 || hoverPlace_ >= 0 || idHover_ >= 0) hover_ = hoverPlace_ = idHover_ = -1, invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::Up || e.kind == draw::MouseKind::DoubleClick) return true;
    }
    if (e.kind == draw::MouseKind::Down && e.button == 0)
        for (const auto& [r, k] : variantChips_)
            if (r.contains(e.pt)) return showVariant(k), true;  // (a variant in the strip: shown at the rect's places)
    if (e.kind == draw::MouseKind::Wheel && puzzle_.contains(e.pt) && picture_) {  // (the example: zoom at the mouse, the fit at least)
        int ox = 0, oy = 0;
        exampleOrigin(ox, oy);
        const float before = zoom_, px = float(e.pt.x - ox) / before, py = float(e.pt.y - oy) / before;  // (the picture's point under the mouse)
        viewZoom_ = std::clamp(viewZoom_ * std::pow(1.25f, draw::wheelDistance(e, 40.0f) / 40.0f), 1.0f, 8.0f);
        int nx = 0, ny = 0;
        exampleOrigin(nx, ny);  // (zoom_ now the new one)
        panX_ += int(float(e.pt.x) - px * zoom_) - nx, panY_ += int(float(e.pt.y) - py * zoom_) - ny;
        exampleOrigin(nx, ny);  // (clamped)
        invalidate();
        return true;
    }
    if (e.button == 2 && (e.kind == draw::MouseKind::Down || panning_)) {  // (the middle button: the example moves while zoomed in)
        if (e.kind == draw::MouseKind::Down && puzzle_.contains(e.pt)) panning_ = true, panFrom_ = e.pt;
        else if (e.kind == draw::MouseKind::Up) panning_ = false;
        return true;
    }
    if (panning_ && e.kind == draw::MouseKind::Move) {
        panX_ += e.pt.x - panFrom_.x, panY_ += e.pt.y - panFrom_.y, panFrom_ = e.pt;
        invalidate();
        return true;
    }
    // (the minimap: a click or a drag scrolls the tiles there)
    if (e.kind == draw::MouseKind::Down && e.button == 0 && minimap_.contains(e.pt)) {
        mmDrag_ = true;
        if (host()) host()->capture(*this, true);
        return minimapScrollTo(e.pt.y), true;
    }
    if (mmDrag_ && e.kind == draw::MouseKind::Move) return minimapScrollTo(e.pt.y), true;
    if (mmDrag_ && e.kind == draw::MouseKind::Up) {
        mmDrag_ = false;
        if (host()) host()->capture(*this, false);
        return true;
    }
    if (e.kind == draw::MouseKind::Wheel && (palette_.contains(e.pt) || minimap_.contains(e.pt))) {
        palScroll_ = std::clamp(palScroll_ - int(draw::wheelDistance(e, float(cell * 3))), 0, palScrollMax());
        invalidate();
        return true;
    }
    if (e.kind == draw::MouseKind::Down && e.button == 0 && dragEdge_ < 0) {  // (an edge between two columns: drag its width)
        if (const int k = edgeAt(e.pt); k >= 0) {
            dragEdge_ = k;
            if (host()) host()->capture(*this, true);
            return true;
        }
    }
    if (dragEdge_ >= 0 && e.kind == draw::MouseKind::Move) {  // (a splitter: the two columns beside the edge, the others stay)
        const Edge g = edges_[size_t(dragEdge_)];
        const int left = colBody_[g.a].left;
        int right = colBody_[g.b].right, least = minColW(g.b == flex_);
        if (matchColumns() && g.b == kColExample && colBody_[kColTiles].left == right)  // (Rectangle match: Template tiles and Mod tiles share the room right of it)
            right = colBody_[kColTiles].right, least += minColW(false);
        const int x = std::clamp(e.pt.x, left + minColW(g.a == flex_), right - least);
        auto unscaled = [](int w) { return w * 100 / scale(100); };
        if (g.a != flex_) colW_[g.a] = unscaled(x - left);
        if (g.b != flex_) colW_[g.b] = unscaled(right - x);
        if (right == colBody_[kColTiles].right && g.b == kColExample && matchColumns())  // (the two grids: Mod tiles' share, so the flexible one is not squeezed past the window; layout splits them)
            colW_[kColTiles] = unscaled(std::max(minColW(false), (right - x) / 2));
        const int k = dragEdge_;
        layout(), invalidate();
        dragEdge_ = k < int(edges_.size()) ? k : -1;
        return true;
    }
    if (dragEdge_ >= 0 && e.kind == draw::MouseKind::Up) {
        dragEdge_ = -1, hoverEdge_ = edgeAt(e.pt), saveWidths();
        if (host()) host()->capture(*this, false);
        invalidate();
        return true;
    }
    if (painting_ && e.kind == draw::MouseKind::Up) {  // (the stroke's end, wherever the button goes up)
        endStroke();
        return true;
    }
    if (const int col = colAt(e.pt); col >= 0) {  // (a column's header: the right button, its menu)
        if (e.kind == draw::MouseKind::Up && e.button == 1) return columnMenu(col, e.pt), true;
        return e.kind == draw::MouseKind::Down;
    }
    if (e.kind == draw::MouseKind::Wheel && side_.contains(e.pt)) {
        sideScroll_ = std::clamp(sideScroll_ - int(draw::wheelDistance(e, float(scale(44) * 2))), 0, std::max(0, sideTotal_ - side_.height()));
        invalidate();
        return true;
    }
    if (e.kind == draw::MouseKind::Down && e.button == 1 && side_.contains(e.pt) && !loading_) {  // (a terrain's row: Rename, Delete)
        const int sy = e.pt.y - side_.top + sideScroll_;
        for (const SideRow& r : sideRows_)
            if (r.value != kSideHeader && sy >= r.y && sy < r.y + r.h) {
                if (isVariantRow(r.value)) return selectValue(r.value), true;  // (a variant: the terrain's own row renames and deletes)
                if (r.value < 0) return selectValue(r.value), setMessage(L"Game tilesets are read-only"), true;
                selectValue(r.value);
                const bool draft = rules().terrains[size_t(r.value)].t.draft;
                switch (shellContextMenuAt(*this, e.pt, {L"Rename\x2026", L"Duplicate with offset\x2026", draft ? L"Mark as verified" : L"Mark as draft", L"Delete\x2026"})) {
                case 1: renameTerrain(r.value); break;
                case 2: duplicateWithOffset(r.value); break;
                case 3: toggleDraft(); break;  // (the row is selected: its terrain)
                case 4: deleteTerrain(r.value); break;
                default: break;
                }
                return true;
            }
        return true;
    }
    if (e.kind == draw::MouseKind::Down && e.button == 0 && side_.contains(e.pt)) {  // (a terrain's row: shown)
        const int sy = e.pt.y - side_.top + sideScroll_;
        for (const SideRow& r : sideRows_)
            if (r.value != kSideHeader && sy >= r.y && sy < r.y + r.h) {
                if (!loading_) {
                    selectValue(r.value);
                    if (const auto* tt = terrain()) {  // (the Tiles: the row the terrain's tiles use most, at the top)
                        std::map<int, int> uses;
                        for (const auto& q : tt->t.pieces)
                            for (int h = 1; h <= 2; ++h)
                                if (!isomrules::nullHalf(q[size_t(h)])) ++uses[q[size_t(h)] >> 4];
                        int g = -1, most = 0;
                        for (const auto& [row, n] : uses)
                            if (n > most) g = row, most = n;
                        if (const int i = g >= 0 ? palIndexOf(g) : -1; i >= 0) {
                            palScroll_ = std::clamp(i * palCell() - scale(4), 0, palScrollMax());
                            setRowShown(g);
                        }
                    }
                }
                return true;
            }
        return true;
    }
    if (e.kind == draw::MouseKind::Wheel && check_.contains(e.pt)) {
        checkScroll_ = std::max(0, checkScroll_ - int(draw::wheelDistance(e, float(scale(kCheckRow) * 2))));
        invalidate();
        return true;
    }
    // (the examples' place under the point: its rect, and the half)
    auto placeAt = [&](draw::Point pt, int& half) -> int {
        if (!picture_ || !puzzle_.contains(pt)) return -1;
        int ox = 0, oy = 0;
        exampleOrigin(ox, oy);
        const int tx = crop_.left + int(float(pt.x - ox) / (32 * zoom_)), ty = crop_.top + int(float(pt.y - oy) / (32 * zoom_));
        if (cutTiles_.count({tx, ty})) return -1;  // (taken off the canvas: ground, no slot)
        for (size_t i = 0; i < places_.size(); ++i)
            if (places_[i].ty == ty && (tx == places_[i].tx || tx == places_[i].tx + 1)) return half = tx - places_[i].tx, int(i);
        return -1;
    };
    if (e.kind == draw::MouseKind::Leave) {
        if (matchHoverTmpl_ >= 0) matchHoverTmpl_ = -1, invalidate();
        if (idHover_ >= 0 || hoverEdge_ >= 0 || palHover_ >= 0 || hoverPlace_ >= 0 || checkHover_ >= 0)
            idHover_ = -1, hoverEdge_ = -1, palHover_ = -1, hoverPlace_ = -1, hover_ = -1, checkHover_ = -1, listHover_ = -1, invalidate();
        return false;
    }
    if (e.kind == draw::MouseKind::Move) {
        if (const int k = edgeAt(e.pt); k != hoverEdge_) hoverEdge_ = k, invalidate();
        int v = -1;
        if (palette_.contains(e.pt) && e.pt.x >= x0) {
            const int g = palGroupAt((e.pt.y - palette_.top + palScroll_) / cell), s = palSubAt(e.pt.x);
            if (g >= 0 && g < int(tileset_.groups.size()) && s >= 0 && s < 16) v = g << 4 | s;
        }
        if (v != palHover_) palHover_ = v, invalidate();
        int half = 0;
        const int i = placeAt(e.pt, half), h = i >= 0 ? places_[size_t(i)].piece : -1;
        if (h != hover_ || half != hoverHalf_ || i != hoverPlace_) hover_ = h, hoverHalf_ = half, hoverPlace_ = i, invalidate();
        if (painting_ && brushValue() >= 0 && h >= 0 && h * 2 + half != lastPaint_) {  // (a drag paints each slot it crosses)
            lastPaint_ = h * 2 + half;
            setTarget(h, half, false), place(uint16_t(brushValue()));
        }
        int cell = -1;  // (the example's tile under the mouse: its ID on hover)
        if (picture_ && puzzle_.contains(e.pt) && crop_.width() > 0) {
            int ox = 0, oy = 0;
            exampleOrigin(ox, oy);
            if (e.pt.x >= ox && e.pt.y >= oy) {
                const int cx = int(float(e.pt.x - ox) / (32 * zoom_)), cy = int(float(e.pt.y - oy) / (32 * zoom_));
                if (cx < crop_.width() && cy < crop_.height()) cell = cy * crop_.width() + cx;
            }
        }
        if (cell != idHover_) {
            idHover_ = cell;
            if (tileIds_ == 1) invalidate();
        }
        int sh = -1;
        if (side_.contains(e.pt))
            for (size_t i = 0; i < sideRows_.size(); ++i)
                if (const int sy = e.pt.y - side_.top + sideScroll_; sideRows_[i].value != kSideHeader && sy >= sideRows_[i].y && sy < sideRows_[i].y + sideRows_[i].h) sh = int(i);
        if (sh != sideHover_) sideHover_ = sh, invalidate();
        const int cdy = e.pt.y - check_.top - scale(kCheckHead) + checkScroll_;
        const int ch = check_.contains(e.pt) && cdy >= 0 ? cdy / scale(kCheckRow) : -1;
        if (ch != checkHover_) {
            checkHover_ = ch, listHover_ = -1;
            if (ch >= 0)
                if (const std::vector<CheckRow> rows = checkRows(); ch < int(rows.size())) listHover_ = rows[size_t(ch)].group;
            invalidate();
        }
        return false;
    }
    if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::Up) && e.button == 1 && t && !loading_) {  // (the right button: the slot's menu)
        int half = 0, k = -1, place = placeAt(e.pt, half);
        if (place >= 0) k = places_[size_t(place)].piece;
        else if (check_.contains(e.pt)) {  // (a custom tile of the checklist)
            const int dy = e.pt.y - check_.top - scale(kCheckHead) + checkScroll_;
            const std::vector<CheckRow> rows = checkRows();
            if (dy >= 0 && dy / scale(kCheckRow) < int(rows.size())) {
                const CheckRow& row = rows[size_t(dy / scale(kCheckRow))];
                const int th = scale(24), xc = check_.left + scale(8) + scale(110) + 2 * th + scale(16);
                half = e.pt.x >= xc + th && e.pt.x < xc + 2 * th ? 1 : e.pt.x >= xc && e.pt.x < xc + th ? 0 : -1;
                if (half >= 0) k = row.piece;
            }
        }
        if (k < 0 && puzzle_.contains(e.pt)) {  // (no slot under it: nothing selected, no brush)
            if (e.kind == draw::MouseKind::Up) deselectAll();
            return true;
        }
        if (k < 0 || k >= int(t->t.pieces.size())) return check_.contains(e.pt);
        if (e.kind == draw::MouseKind::Up) slotMenu(k, half, e.pt, place);
        return true;
    }
    if (e.kind == draw::MouseKind::Down && e.button == 0 && (e.mods & draw::kAlt) && t) {  // (Alt+click in the example: its tile is the brush)
        int half = 0;
        if (const int at = placeAt(e.pt, half); at >= 0) {
            const int k = places_[size_t(at)].piece;
            if (k >= 0 && k < int(t->t.pieces.size())) {
                const uint16_t v = t->t.pieces[size_t(k)][size_t(1 + half)];
                if (isomrules::nullHalf(v)) setMessage(L"Rect " + std::to_wstring(t->t.pieces[size_t(k)][0]) + L": half is NULL");
                else pickBrush(v), showRow(v >> 4, v);
            }
            return true;
        }
    }
    if (e.kind == draw::MouseKind::Down) nudgeSlot_ = -1;
    if (e.kind != draw::MouseKind::Down || e.button != 0 || !t || loading_) return false;
    if (int half = 0; placeAt(e.pt, half) >= 0) {
        const int k = places_[size_t(placeAt(e.pt, half))].piece;
        if (brushValue() >= 0 && !(e.mods & draw::kCtrl) && k >= 0) {  // (the brush paints the slot; a drag goes on painting)
            painting_ = true, strokeSaved_ = false, lastPaint_ = k * 2 + half;
            if (host()) host()->capture(*this, true);
            setTarget(k, half, false), place(uint16_t(brushValue()));
            slotFocus(true);
            return true;
        }
        setTarget(k, half);
        slotFocus(true);
        if (matchMode_ && k >= 0) selectTemplateOf(k, half);  // (Rectangle match: its template tile selected)
        if (e.mods & draw::kCtrl) {  // (its tiles in the palette: the half clicked)
            const auto& q = t->t.pieces[size_t(target_)];
            if (isomrules::nullHalf(q[size_t(1 + half)])) setMessage(L"Rect " + std::to_wstring(q[0]) + L": half is NULL");
            else showRow(q[1 + half] >> 4, q[1 + half]);
        }
        invalidate();
        return true;
    }
    if (puzzle_.contains(e.pt) && picture_ && !(e.mods & draw::kAlt)) return deselectAll(), true;  // (off the slots: nothing selected)
    if (check_.contains(e.pt)) {  // (a row of the checklist: its rect is the target; the half: the custom tile clicked, then
        // selected for the Tiles: the tile under the mouse there shows in it, a click puts it in)
        slotFocus(false);
        const int dy = e.pt.y - check_.top - scale(kCheckHead) + checkScroll_;
        const std::vector<CheckRow> rows = checkRows();
        if (dy >= 0 && dy / scale(kCheckRow) < int(rows.size())) {
            const CheckRow& row = rows[size_t(dy / scale(kCheckRow))];
            const int th = scale(24), xc = check_.left + scale(8) + scale(110) + 2 * th + scale(16);  // (the custom tiles' left)
            if (row.piece >= 0) {
                const int half = e.pt.x >= xc + th && e.pt.x < xc + 2 * th ? 1 : e.pt.x >= xc && e.pt.x < xc + th ? 0 : -1;
                const int k = target_ >= 0 && t->t.pieces[size_t(target_)][0] == row.group ? target_ : row.piece;  // (the variant shown: it stays)
                setTarget(k, half);
                if (half >= 0) slotFocus(true);
                const auto& q = t->t.pieces[size_t(k)];  // (the Tiles show its tiles; a NULL rect: the template's group)
                const uint16_t v = !isomrules::nullHalf(q[size_t(1 + targetHalf_)]) ? q[size_t(1 + targetHalf_)] : q[size_t(2 - targetHalf_)];
                if (!isomrules::nullHalf(v)) showRow(v >> 4, wide_ ? v & ~1 : v);
                else showRow(q[0], -1);
            }
        }
        return true;
    }
    if (palette_.contains(e.pt) && e.pt.x >= x0) {
        const int g = palGroupAt((e.pt.y - palette_.top + palScroll_) / cell), s = palSubAt(e.pt.x);
        if (g >= 0 && g < int(tileset_.groups.size()) && s >= 0 && s < 16 && tileset_.megatileFor(uint16_t(g << 4 | s)) > 0)
        {
            if ((e.mods & draw::kShift) && target_ >= 0) fillFromRow(g), blinkOn_ = true;  // (Shift: the whole row, each pair a variant)
            else if (slotKeys_ && target_ >= 0) place(uint16_t(g << 4 | s)), blinkOn_ = true;  // (a slot selected (blinking): the tile goes into it)
            else pickBrush(brush_ == (g << 4 | s) ? -1 : g << 4 | s);  // (the brush again: none)
        }
        return true;
    }
    return false;
}

std::wstring IsomRulesView::tip(draw::Point p) {
    const auto* t = terrain();
    if (!t) return {};
    if (matchMode_ && cmp_.contains(p)) {  // (the compare pane)
        for (const auto& [r, k] : choiceRects_)
            if (r.contains(p)) return (k == 0 ? std::wstring(L"Choice 1: the suggestion") : L"Choice " + std::to_wstring(k + 1) + L": by pixel match") + L". Click to put it in (" + std::to_wstring(k + 1) + L")";
        const CmpLayout L = cmpLayout();
        if (p.x < L.x1) return L"The selected template tile. Arrows: move; Tab: next suggestion";
        if (p.x < L.x2) return L"Its mod tile: the one under the mouse in Mod tiles, else the match, else the suggestion";
        if (L.colW && p.x >= L.colX) return L"Matched tiles, suggestions, and how many are clear (far ahead of the other tiles)";
        return {};
    }
    if (matchMode_ && borderLabel_.contains(p)) return L"The bordering terrain";
    if (matchMode_ && shiftLabel_.contains(p)) return L"Step the edge tiles to the previous or next offset where each is a tile (Ctrl+Shift+Left/Right)";
    if (matchMode_ && matchArea_.contains(p)) return matchTip(p);  // (Rectangle match: the cell's rect, variant and mod pair)
    const int cell = palCell(), x0 = palLeft();
    if (palette_.contains(p) && p.x >= x0) {
        const int g = palGroupAt((p.y - palette_.top + palScroll_) / cell), s = palSubAt(p.x);
        if (g < 0 || s < 0) return {};
        return std::to_wstring(g) + L"." + std::to_wstring(s) + (g < int(rowNames_.size()) && !rowNames_[size_t(g)].empty() ? L"  \x00b7  " + rowNames_[size_t(g)] : L"");
    }
    if (const int col = colAt(p); col >= 0) {
        return std::wstring(colName(col)) + L". Right-click: move the column or hide it";
    }
    if (check_.contains(p) && checkHover_ >= 0) {
        const std::vector<CheckRow> rows = checkRows();
        if (checkHover_ < int(rows.size())) {
            const CheckRow& row = rows[size_t(checkHover_)];
            return L"rect " + std::to_wstring(row.group) + (row.more ? L"  \x00b7  " + std::to_wstring(row.more + 1) + L" variants" : L"") +
                   (visibleGroups_.count(row.group) || std_ >= 0 ? L"" : L"  \x00b7  not on the terrain canvas");
        }
    }
    if (hover_ >= 0 && hover_ < int(t->t.pieces.size())) {
        const auto& q = t->t.pieces[size_t(hover_)];
        auto half = [](uint16_t v) { return isomrules::nullHalf(v) ? std::wstring(L"NULL") : std::to_wstring(v >> 4) + L"." + std::to_wstring(v & 15); };
        return roleOf(q[0]) + L" (rect " + std::to_wstring(q[0]) + L") \x2192 " + half(q[1]) + L" " + half(q[2]);
    }
    return {};
}

IsomRulesView gTerrainMapperView(true);
void terrainMapperModifiers() { gTerrainMapperView.modifiersChanged(); }  // (main_sdl.cpp: the host's modifier hook)

// Tools > Cosmonarchy > Mod terrain mapper: the same editor with rules of its own, its list by archetype.
void terrainMapperShow() {
    gTerrainMapperView.open();
    shellShowTerrainMapperWindow();
}
// The program's end: the window's worker stops (before the windows and the game data go).
void isomRulesShutdown() { gTerrainMapperView.shutdown(); }
// Quit: the editors' unsaved rules ask first (false: the quit stops).
bool isomRulesConfirmQuit() { return gTerrainMapperView.confirmClose(); }
// The quit stopped after all (a later question's Cancel): the edits not saved go now, as Do not save said.
void isomRulesQuitStopped() { gTerrainMapperView.dropDiscarded(); }
