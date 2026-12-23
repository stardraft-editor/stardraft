// The Mod terrain mapper (views_isom_rules.inc): its menus, the match with the game's tiles, the comparison and the
// suggestions.

void IsomRulesView::paintCompare(draw::Canvas& c) {
    if (cmp_.width() <= 0) return;
    c.fill(cmp_, 0x151515);
    c.fill({cmp_.left, cmp_.top, cmp_.right, cmp_.top + 1}, kBorder);
    const CmpLayout L = cmpLayout();
    const int pad = L.pad, gap = L.gap, lh = L.lh, size = L.size, x0 = L.x0, x1 = L.x1, x2 = L.x2;
    const int bh = scale(stardraft::kit::kButtonH), bottom = cmp_.bottom - pad;
    auto place = [&](stardraft::kit::Button& b, draw::Rect r) { if (b.frame() != r) b.setFrame(r); };
    const draw::Rect none{0, 0, 0, 0};
    // (Accept all: at the bottom of the right column, while there are suggestions)
    {  // (Accept all and its least match beside it)
        const bool on = !sugg_.empty() && L.colW;
        const int pw = scale(84);
        place(cmpAll_, on ? draw::Rect{L.colX, bottom - bh, L.colX + L.colW - pw - scale(6), bottom} : none);
        if (const draw::Rect r = on ? draw::Rect{L.colX + L.colW - pw, bottom - bh, L.colX + L.colW, bottom} : none; allPick_.frame() != r) allPick_.setFrame(r);
    }
    const MatchCell* sel = selectedCell();
    const bool hasSugg = sel && sugg_.count(sel->v);
    const int bw = std::min(scale(200), L.midR - x2);
    // (the selected tiles mapped: Clear, at the bottom of the middle; a suggestion's buttons go over it)
    const bool mapped = matchSelOn_ && std::any_of(matchCells_.begin(), matchCells_.end(), [&](const MatchCell& m) {
        return matchInSel(m.row, m.col) && std::any_of(m.targets.begin(), m.targets.end(), [&](const MatchTarget& x) { return !isomrules::nullHalf(matchTile(x)); });
    });
    auto buttons = [&](bool on) {  // (the selected tile's: Find alternative over Accept suggestion, at the bottom of the middle)
        const bool sugg = on && hasSugg && bw >= scale(140), clear = on && mapped && bw >= scale(140);
        const int base = clear ? bottom - bh - scale(6) : bottom;  // (Clear at the bottom, the suggestion's buttons over it)
        place(cmpClear_, clear ? draw::Rect{x2, bottom - bh, x2 + bw, bottom} : none);
        place(cmpAccept_, sugg ? draw::Rect{x2, base - bh, x2 + bw, base} : none);
        place(cmpAlt_, sugg ? draw::Rect{x2, base - 2 * bh - scale(6), x2 + bw, base - bh - scale(6)} : none);
    };
    const draw::Color text = 0xE0E0E0, dim = 0x9A9A9A;  // (the pane is dark in both themes)
    choiceRects_.clear();  // (made again below; none while nothing is shown)
    if (!sel) {
        buttons(false);
        return void(c.text({x0, cmp_.top, L.midR, cmp_.bottom}, L"Select a template tile", dim,
                           draw::kMiddle | draw::kEllipsis));
    }
    auto tile = [](uint16_t v) { return std::to_wstring(v >> 4) + L"." + std::to_wstring(v & 15); };
    uint16_t mod = kNullId;
    std::wstring what;
    if (choiceHover_ >= 0 && sugg_.count(sel->v))
        if (const std::vector<uint16_t> list = choicesOf(*sel); choiceHover_ < int(list.size()))
            mod = list[size_t(choiceHover_)], what = L"choice " + std::to_wstring(choiceHover_ + 1);
    if (mod == kNullId && matchHoverRow_ >= 0 && palGroupAt(matchHoverRow_) >= 0) mod = uint16_t(palGroupAt(matchHoverRow_) * 16 + matchHoverCol_), what = L"under the mouse";
    if (mod == kNullId)
        for (const MatchTarget& x : sel->targets)
            if (const uint16_t v = matchTile(x); mod == kNullId && !isomrules::nullHalf(v)) mod = v, what = L"matched";
    if (mod == kNullId)
        if (const auto s = sugg_.find(sel->v); s != sugg_.end()) {
            mod = s->second.mod, what = s->second.confidence >= kSure ? L"suggested, clear" : L"suggested, close";
            const auto a = altAt_.find(sel->v);
            if (const auto o = altConf_.find(sel->v); a != altAt_.end() && o != altConf_.end() && s->second.mod != o->second.first)
                what = L"suggestion " + std::to_wstring(a->second.first + 1) + L"/" + std::to_wstring(a->second.second.size());
        }
    const int top = cmp_.top + pad, y = top + lh;  // (the labels' line, then the tiles)
    c.text({x0, top, x0 + size, y}, L"Template " + tile(sel->v), text, draw::kMiddle | draw::kEllipsis);
    drawFrom(c, matchTs_, sel->v, {x0, y, x0 + size, y + size});
    c.frame({x0 - 1, y - 1, x0 + size + 1, y + size + 1}, kBorder, 1);
    buttons(true);
    if (mod == kNullId) {  // (no match, no suggestion: why, and what to do)
        c.frame({x1 - 1, y - 1, x1 + size + 1, y + size + 1}, kBorder, 1);
        const std::wstring why = noDataFor(sel->v);
        c.text({x1, top, L.midR, y}, why.empty() ? L"No suggestion" : why, why.empty() ? dim : text, draw::kMiddle | draw::kEllipsis);
        return void(c.text({x1, y, x1 + size, y + size}, L"Hover a mod tile", dim, draw::kCenter | draw::kMiddle | draw::kEllipsis));
    }
    // (the label: what it is (a suggestion, the match, the tile under the mouse), the tile, how alike the two are)
    const bool isSugg = what.rfind(L"suggest", 0) == 0;
    const int pc = int(std::lround(100 * pct(sel->v, mod)));
    std::wstring label = L"Mod " + tile(mod) + L" \x00b7 " + std::to_wstring(pc) + L"%";
    if (isSugg) {
        if (what.rfind(L"suggestion ", 0) == 0) label += L" \x00b7 choice " + what.substr(11);  // ("2/8")
        else label += what == L"suggested, clear" ? L" \x00b7 clear" : L" \x00b7 close";
    } else label += what == L"matched" ? L" \x00b7 matched" : what.rfind(L"choice ", 0) == 0 ? L" \x00b7 " + what : L" \x00b7 hover";
    c.text({x1, top, L.midR, y}, label, text, draw::kMiddle | draw::kEllipsis);
    drawTile(c, mod, {x1, y, x1 + size, y + size});
    c.frame({x1 - 1, y - 1, x1 + size + 1, y + size + 1}, kBorder, 1);
    // (its choices, numbered (a badge on each), its pixel match under it: 1 to 6 or a click puts one in; the one shown framed)
    if (const std::vector<uint16_t> list = hasSugg ? choicesOf(*sel) : std::vector<uint16_t>{}; !list.empty()) {
        const int roomH = (bottom - (hasSugg && bw >= scale(140) ? 2 * bh + scale(6) + gap : 0) - (mapped && bw >= scale(140) ? bh + scale(6) : 0)) - y - scale(18);
        const int th = std::clamp(roomH, scale(24), scale(52)), step = th + scale(8);
        const uint16_t shown = shownMod();
        int cx = x2;
        for (int k = 0; k < int(list.size()) && k < kChoices && cx + th <= L.midR; ++k, cx += step) {
            const draw::Rect r{cx, y, cx + th, y + th};
            const bool on = list[size_t(k)] == shown;
            drawTile(c, list[size_t(k)], r);
            c.frame({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, on ? kMarkAmber : k == choiceHover_ ? draw::Color(0xFFFFFF) : kBorder, on || k == choiceHover_ ? scale(2) : 1);
            const int bd = scale(14);  // (the number's badge, top left)
            c.fill({r.left, r.top, r.left + bd, r.top + bd}, on ? kMarkAmber : draw::Color(0x000000), 200);
            c.text({r.left, r.top, r.left + bd, r.top + bd}, std::to_wstring(k + 1), on ? draw::Color(0x000000) : text, draw::kCenter | draw::kMiddle);
            const int pk = int(std::lround(100 * pct(sel->v, list[size_t(k)])));
            c.text({r.left - scale(6), r.bottom + scale(2), r.right + scale(6), r.bottom + scale(18)}, std::to_wstring(pk) + L"%", on ? text : dim, draw::kCenter | draw::kMiddle);
            choiceRects_.push_back({r, k});
        }
    }
}

void IsomRulesView::updateMenus() {
    if (menuKey_ == menuKey() || bar_.openIndex() >= 0) return;
    menuKey_ = menuKey();
    using Item = stardraft::kit::MenuItem;
    auto item = [this](std::wstring label, std::wstring keys, std::function<void()> run, bool enabled = true) {
        Item it;
        it.label = std::move(label), it.shortcut = std::move(keys), it.enabled = enabled;
        it.run = [this, run = std::move(run)] { run(), focus(); };  // (the keys go back to the editor, not the menu bar)
        return it;
    };
    auto check = [&](std::wstring label, std::wstring keys, bool on, std::function<void()> run, bool enabled = true) {
        Item it = item(std::move(label), std::move(keys), std::move(run), enabled);
        it.checked = on;
        return it;
    };
    // (Pick choice > 1 to 6: the selected tile's choices, by pixel match)
    auto pickChoices = [&](bool enabled) {
        Item it = item(L"Pick choice", L"", [] {}, enabled);
        for (int k = 0; k < kChoices; ++k) it.sub.push_back(item(L"Choice " + std::to_wstring(k + 1), std::to_wstring(k + 1), [this, k] { acceptChoice(k); }, enabled));
        return it;
    };
    // (a radio item: picking the one that is on does nothing)
    auto radio = [&](std::wstring label, std::wstring keys, bool on, std::function<void()> run, bool enabled = true) {
        Item it = item(std::move(label), std::move(keys), [on, run = std::move(run)] { if (!on) run(); }, enabled);
        it.checked = on, it.radio = true;
        return it;
    };
    Item sep;
    sep.separator = true;
    const auto* t = terrain();
    const bool own = t != nullptr;  // (a terrain of the rules: a game border is read-only)
    std::vector<Item> file = {item(L"New", L"", [this] { newFile(); }), item(L"New terrain\x2026", L"Ctrl+N", [this] { newTerrain(); }), sep,
                              item(L"Open\x2026", L"Ctrl+O", [this] { loadFile(); }), item(L"Open default rules", L"", [this] { loadDefault(); }), sep,
                              item(L"Save", L"Ctrl+S", [this] { save(false); }), item(L"Save as\x2026", L"Ctrl+Shift+S", [this] { save(true); })};
    std::vector<Item> edit = {item(L"Undo", L"Ctrl+Z", [this] { undo(false); }, !undo_.empty()),
                              item(L"Redo", L"Ctrl+Y", [this] { undo(true); }, !redo_.empty()), sep,
                              item(L"Set target to NULL", L"Del", [this] { setNull(); }, own),
                              item(L"Clear all rects", L"", [this] { clearTerrain(); }, own),
                              item(L"Copy tiles from\x2026", L"", [this] { copyFrom(); }, own),
                              item(L"Match by offset", L"Ctrl+Shift+M", [this] { matchByOffset(); }, own), sep,
                              item(L"Accept selected", L"Ctrl+A", [this] { acceptSuggestions(false); }, own && matchMode_),
                              item(L"Accept clear", L"Shift+Enter", [this] { acceptSuggestions(true); }, own && matchMode_),
                              item(L"Clear mapping", L"Delete", [this] { matchClear(); }, own && matchMode_),
                              item(allLabel(), L"Ctrl+Shift+A", [this] { acceptSuggestions(false, true); }, own && matchMode_),
                              item(L"Next choice", L"Ctrl+F", [this] { nextAlternative(); }, own && matchMode_),
                              pickChoices(own && matchMode_),
                              item(L"Next suggestion", L"Tab", [this] { selectNextSuggestion(matchSelOn_ ? matchSelTop() : -1, matchSelOn_ ? matchSelLeft() : -1), invalidate(); }, own && matchMode_),
                              item(L"Previous suggestion", L"Shift+Tab", [this] { selectPrevSuggestion(), invalidate(); }, own && matchMode_),
                              item(L"Keep original", L"Ctrl+Shift+K", [this] { keepOriginal(); }, own && matchMode_),
                              sep,
                              item(L"Toggle verified/draft", L"Ctrl+D", [this] { toggleDraft(); }, own), sep,
                              check(L"Linked rows", L"", linkRows_, [this] { toggleLinkRows(); }), sep,
                              item(L"Restore removed pieces", L"", [this] { restoreRemoved(); },
                                   !shapeKey_.empty() && (!hiddenOf(shapeKey_).empty() || !cutOf(shapeKey_).empty())), sep,
                              radio(L"Select a tile pair", L"Ctrl+T", wide_, [this] { toggleWidth(); }),
                              radio(L"Select a single tile", L"Ctrl+T", !wide_, [this] { toggleWidth(); })};
    std::vector<Item> terrainMenu = {item(L"Next NULL rect", L"Ctrl+L", [this] { nextNull(); }, own),
                                     item(L"Next group block", L"Ctrl+M", [this] { nextMyRows(); }, own), sep,
                                     item(L"Next variant", L"Ctrl+]", [this] { stepVariant(1); }, own),
                                     item(L"Previous variant", L"Ctrl+[", [this] { stepVariant(-1); }, own),
                                     item(L"Next unpaired variant", L"Ctrl+K", [this] { nextDifferingVariant(); }, own), sep,
                                     item(L"Rename terrain\x2026", L"F2", [this] { renameTerrain(sel_); }, own),
                                     item(L"Duplicate with offset\x2026", L"", [this] { duplicateWithOffset(sel_); }, own && sel_ >= 0),
                                     item(L"Delete terrain\x2026", L"", [this] { deleteTerrain(sel_); }, own)};
    Item ids;
    ids.label = L"Tile IDs";
    for (int m = 0; m < 3; ++m) ids.sub.push_back(radio(m == 0 ? L"Off" : m == 1 ? L"On hover" : L"Always", L"", tileIds_ == m, [this, m] { setTileIds(m); }));
    Item cols;
    cols.label = L"Columns";
    for (int c = 0; c < 4; ++c)
        cols.sub.push_back(check(colName(c), L"", colShown_[c], [this, c] { setColumnShown(c, !colShown_[c]), saveColumns(), layout(), invalidate(); }));
    std::vector<Item> view = {radio(L"All tile groups", L"Ctrl+G", !palMine_, [this] { togglePalMine(); }),
                              radio(L"This terrain's tile groups", L"Ctrl+G", palMine_, [this] { togglePalMine(); }), sep,
                              check(L"Reference overlay", L"Ctrl+R", refOn_, [this] { toggleReference(); }),
                              check(L"Rect frames", L"Ctrl+H", frames_, [this] { toggleFrames(); }),
                              check(L"Height overlay", L"Ctrl+E", heights_, [this] { toggleHeights(); }),
                              check(L"Matched tiles overlay", L"", ovMine_, [this] { toggleOverlay(ovMine_); }, matchMode_),
                              check(L"Suggested tiles overlay", L"", ovSugg_, [this] { toggleOverlay(ovSugg_); }, matchMode_),
                              check(L"Other terrains' tiles overlay", L"", ovOthers_, [this] { toggleOverlay(ovOthers_); }, matchMode_),
                              check(L"Unmapped tiles overlay", L"", ovUnmapped_, [this] { toggleOverlay(ovUnmapped_); }, matchMode_), sep, ids, cols};
    bar_.setMenus({{L"File", std::move(file)}, {L"Edit", std::move(edit)}, {L"Terrain", std::move(terrainMenu)}, {L"View", std::move(view)}});
}

void IsomRulesView::updateSuggestions() {
    const auto* t = terrain();
    std::string key;
    if (t && matchTs_ && !matchCells_.empty()) {
        key = std::to_string(t->t.id) + "/" + std::to_string(reinterpret_cast<uintptr_t>(matchTs_)) + "/";
        if (const auto* sp = searchSpace())
            for (int g : *sp) key += "s" + std::to_string(g);
        for (const auto& p : t->t.pieces) key += std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + ";";
    }
    if (key == suggKey_) return;
    suggKey_ = key, sugg_.clear(), searched_.clear();
    if (key.empty()) return;
    stardraft::tilematch::Input in;
    in.tmplTs = matchTs_, in.modTs = &tileset_;
    if (const auto* sp = searchSpace()) in.onlyGroups = *sp;
    // (the inside's tiles get suggestions only once one of them is matched: the mod's inside is often far from its
    // edges, and a flat texture looks like any tile)
    const int sg = insideGroup(t->t);
    auto inside = [&](const MatchCell& m) {
        return std::any_of(m.targets.begin(), m.targets.end(), [&](const MatchTarget& x) { return sg >= 0 && (x.g == sg || x.g == sg + 1); });
    };
    // (the edges likewise only once one edge tile is matched: the inside's matches say nothing of the ground's colours)
    bool insideKnown = false, edgeKnown = false;
    for (const MatchCell& m : matchCells_)
        for (const MatchTarget& x : m.targets)
            if (!isomrules::nullHalf(matchTile(x))) (inside(m) ? insideKnown : edgeKnown) = true;
    insideKnown_ = insideKnown, edgeKnown_ = edgeKnown, insideTiles_.clear();  // (the pane says what is missing)
    for (const MatchCell& m : matchCells_)
        if (inside(m)) insideTiles_.insert(m.v);
    std::map<std::pair<uint16_t, int>, std::array<uint16_t, 2>> halves;
    for (const MatchCell& m : matchCells_) {
        if (inside(m) ? insideKnown : edgeKnown) in.slots.push_back(m.v);
        for (const MatchTarget& x : m.targets) {
            halves[{x.g, x.k}][size_t(x.h)] = m.v;
            if (const uint16_t v = matchTile(x); !isomrules::nullHalf(v) && !in.known.count(m.v)) in.known[m.v] = v;
        }
    }
    for (const auto& [k, h] : halves)
        if (h[0] && h[1]) in.pairs.push_back(h);
    // (siblings: the other terrains made from the same game border with the same template rects (the same art on
    // other grounds), each its tiles at the template's tiles)
    if (const auto* rs = rulesOrNull())
        for (const auto& o : rs->terrains) {
            if (&o == t || o.baseEra != t->baseEra || o.baseGround != t->baseGround || o.baseTerrain != t->baseTerrain ||
                o.t.templateEra != t->t.templateEra || stardraft::terrainrules::templateOf(tileset_, o.t) != stardraft::terrainrules::templateOf(tileset_, t->t))
                continue;
            std::map<uint16_t, uint16_t> sib;
            for (const MatchCell& m : matchCells_)
                for (const MatchTarget& x : m.targets) {
                    const std::vector<int> cells = cellsIn(&o, x.g, vanillaVariants(x.g));
                    if (x.k < int(cells.size()) && cells[size_t(x.k)] >= 0)
                        if (const uint16_t v = o.t.pieces[size_t(cells[size_t(x.k)])][size_t(1 + x.h)]; !isomrules::nullHalf(v)) {
                            sib[m.v] = v;
                            break;
                        }
                }
            if (!sib.empty()) in.siblings.push_back(std::move(sib));
        }
    if (!in.slots.empty() || !in.onlyGroups.empty()) searched_ = stardraft::tilematch::searchGroups(in);  // (a set search space: shown before the first match too)
    for (const auto& s : stardraft::tilematch::suggest(in)) sugg_[s.tmpl] = s;
    altAt_.clear(), altConf_.clear(), pctCache_.clear();
}

void IsomRulesView::matchByOffset() {
    if (loading_) return setMessage(L"Tileset loading");
    if (sel_ < 0 || target_ < 0) return setMessage(L"Select a rect with the mod's tiles first: its tiles set the offset");
    auto* tp = &rules().terrains[size_t(sel_)];
    if (target_ >= int(tp->t.pieces.size())) return;
    const auto sample = tp->t.pieces[size_t(target_)];
    if (isomrules::nullHalf(sample[1]) || isomrules::nullHalf(sample[2])) return setMessage(L"Put the mod's tiles in the selected rect first: its tiles set the offset");
    // The template's rects by role: the base border's (in its own tileset) or this tileset's.
    const auto [tg, tt] = stardraft::terrainrules::templateOf(tileset_, tp->t);
    const std::vector<stardraft::terrainrules::TemplateRect> own = stardraft::terrainrules::templateRects(tplTs(tp->t), tg, tt);
    std::map<uint16_t, uint16_t> baseGroup;  // (a rect here -> the base's rect: its left group)
    int pairedByShape = -1;
    if (baseApart(*tp) && !tp->t.foreign()) {
        stardraft::Tileset other;
        std::string err;
        if (tp->baseEra != int(era()) && !loadTileset(other, tp->baseEra, true, err)) return setMessage(L"Base tileset: " + widen(err));
        baseGroup = baseRectsOf(own, stardraft::terrainrules::templateRects(tp->baseEra == int(era()) ? tileset_ : other, tp->baseGround, tp->baseTerrain), &pairedByShape);
    } else
        for (const auto& r : own) baseGroup.emplace(r.group, r.group);
    const auto sb = baseGroup.find(sample[0]);
    if (sb == baseGroup.end()) return setMessage(L"The selected rect is not in the template");
    // (the offset: the sample's left group against the base rect's; its right tile keeps its place beside the left)
    const int off = int(sample[1] >> 4) - int(sb->second);
    const int rightDelta = int(sample[2]) - int(sample[1]);
    // (a packed set: the rect's halves side by side in one row (k, k+1), the rects one pair after the other in the
    // template's order (8 to a row), as the mod's sets often are; the vanilla layout: a row for each half)
    const bool packed = rightDelta == 1 && (sample[1] & 1) == 0;
    std::vector<uint16_t> order;  // (the template's rects in its order: the base's groups)
    for (const auto& [g, b] : baseGroup) order.push_back(b);
    std::sort(order.begin(), order.end());
    auto rank = [&](uint16_t b) { return int(std::lower_bound(order.begin(), order.end(), b) - order.begin()); };
    const int sampleRank = rank(sb->second);
    if (!remember()) return;
    tp = &rules().terrains[size_t(sel_)];
    auto& m = tp->t;
    int matched = 0, empty = 0, noPicture = 0;
    for (const auto& r : own) {
        bool hasTile = false;
        for (const auto& p : m.pieces) hasTile = hasTile || (p[0] == r.group && !isomrules::nullHalf(p[1]) && !isomrules::nullHalf(p[2]));
        if (hasTile) continue;
        ++empty;
        const auto b = baseGroup.find(r.group);
        if (b == baseGroup.end()) continue;
        const int g = packed ? int(sample[1] >> 4) : int(b->second) + off;
        const int left = packed ? int(sample[1]) + 2 * (rank(b->second) - sampleRank) : g * 16 + int(sample[1] & 15), right = left + rightDelta;
        if (g < 0 || right < 0 || left > 0xFFFF || right > 0xFFFF || tileset_.megatileFor(uint16_t(left)) <= 0 || tileset_.megatileFor(uint16_t(right)) <= 0) {
            ++noPicture;
            continue;
        }
        for (auto& p : m.pieces)
            if (p[0] == r.group) {
                p[1] = uint16_t(left), p[2] = uint16_t(right);
                break;
            }
        ++matched;
    }
    changed();
    setMessage((packed ? std::wstring(L"Matched as a packed set (pairs side by side, in the template's order)")
                       : L"Matched by offset " + std::wstring(off >= 0 ? L"+" : L"") + std::to_wstring(off) + L" groups") + L": " + std::to_wstring(matched) + L" of " +
               std::to_wstring(empty) + L" empty rects" + (noPicture ? L"; " + std::to_wstring(noPicture) + L" left NULL (no picture there)" : L"") +
               (pairedByShape >= 0 && pairedByShape < int(own.size()) ? L"; " + std::to_wstring(int(own.size()) - pairedByShape) + L" rects paired with the template by name or order, not shape" : L"") + L". Ctrl+Z: undo");
}

void IsomRulesView::paintMatch(draw::Canvas& c) {
    const auto* t = terrain();
    matchLayout();
    if (const int top = std::max(0, matchTotal_ - matchArea_.height()); matchScroll_ > top) matchScroll_ = top, matchLayout();
    matchBar_.setRange(matchTotal_, matchArea_.height()), matchBar_.setPos(matchScroll_);
    const int pad = scale(8), cell = palCell(), x0 = matchX0();
    if (!t || !matchTs_) return c.text({matchArea_.left + pad, matchArea_.top + pad, matchArea_.right, matchArea_.top + scale(30)}, L"Loading the template's tileset", kDim, draw::kMiddle);
    updateSuggestions();
    c.pushClip(matchArea_);
    for (size_t i = 0; i < matchRows_.size(); ++i) {
        const int y = matchArea_.top + pad + int(i) * cell - matchScroll_;
        if (y + cell < matchArea_.top || y > matchArea_.bottom) continue;
        c.text({matchArea_.left + scale(4), y, x0 - scale(4), y + cell}, std::to_wstring(matchRows_[i]), kDim, draw::kMiddle | draw::kRight);  // (its group, as Mod tiles)
        c.fill({x0, y, x0 + 16 * cell + 1, y + cell + 1}, kBorder);  // (the grid's lines)
        for (int k = 0; k < 16; ++k) c.fill({x0 + k * cell + 1, y + 1, x0 + (k + 1) * cell, y + cell}, 0x000000);
    }
    for (size_t i = 0; i < matchCells_.size(); ++i) {
        const MatchCell& m = matchCells_[i];
        if (m.r.bottom < matchArea_.top || m.r.top > matchArea_.bottom) continue;
        const draw::Rect r{m.r.left + 1, m.r.top + 1, m.r.right, m.r.bottom};
        drawFrom(c, matchTs_, m.v, r);
        if (heights_) paintTileHeights(c, m.v, r, matchTs_);  // (the Overlays: as over Mod tiles)
        bool matched = !m.targets.empty();
        for (const MatchTarget& x : m.targets) matched = matched && !isomrules::nullHalf(matchTile(x));
        if (matched) {
            const int px = markPixel(r.width());
            if (ovMine_) pixelMark(c, r.right - 7 * px, r.top, px, Mark::Check, kMarkGreen);  // (mapped: a check, top right)
        } else {
            if (const auto s = sugg_.find(m.v); ovSugg_ && s != sugg_.end()) {  // (a suggestion: a dot (sure) or a ring, bottom right)
                const int px = markPixel(r.width());
                pixelMark(c, r.right - 7 * px, r.bottom - 7 * px, px, s->second.confidence >= kSure ? Mark::Dot : Mark::Ring, kMarkAmber);
            }
            if (ovUnmapped_) {  // (unmapped: an orange frame and a !, top left, twice the size: to be found among the rest)
                const int px = 2 * markPixel(r.width());
                c.frame(r, kMarkOrange, std::max(2, scale(2)));
                pixelMark(c, r.left + scale(2), r.top + scale(2), px, Mark::Bang, kMarkOrange);
            }
        }
    }
    if (ovUnmapped_ && matchTotal_ > 0) {  // (the rows with unmapped tiles: orange ticks at the grid's right edge, over the whole list)
        const int tx = std::max(x0 + 16 * cell + scale(3), matchArea_.right - scale(14)), th = std::max(2, scale(3));
        std::set<int> rows;
        for (const MatchCell& m : matchCells_) {
            bool matched = !m.targets.empty();
            for (const MatchTarget& x : m.targets) matched = matched && !isomrules::nullHalf(matchTile(x));
            if (!matched) rows.insert(m.row);
        }
        for (int row : rows) {
            const int y = matchArea_.top + int(int64_t(pad + row * cell) * matchArea_.height() / std::max(1, matchTotal_));
            c.fill({tx, y, tx + scale(6), y + th}, kMarkOrange);
        }
    }
    for (const MatchCell& m : matchCells_)  // (the tile under the mouse: white, thin)
        if (matchHoverTmpl_ >= 0 && m.v == uint16_t(matchHoverTmpl_) && !matchInSel(m.row, m.col)) c.frame({m.r.left, m.r.top, m.r.right + 1, m.r.bottom + 1}, 0xFFFFFF, scale(2));
    if (matchSelOn_) {  // (the selected block)
        const int sx = x0 + matchSelLeft() * cell, sy = matchArea_.top + pad + matchSelTop() * cell - matchScroll_;
        c.fill({sx, sy, sx + matchSelCols() * cell + 1, sy + matchSelRows() * cell + 1}, kAccent, 60);
        c.frame({sx, sy, sx + matchSelCols() * cell + 1, sy + matchSelRows() * cell + 1}, kAccent, scale(2));
    }
    c.popClip();
}

void IsomRulesView::copyFrom() {
    if (loading_) return;
    if (sel_ < 0) return setMessage(std_ >= 0 ? L"Standard terrains are read-only" : L"Select a terrain first");
    auto& ts = rules();
    std::vector<ListPickItem> items;
    for (size_t i = 0; i < ts.terrains.size(); ++i) {
        if (int(i) == sel_ || ts.terrains[i].t.variantOf) continue;
        const stardraft::Tileset& tts = tplTs(ts.terrains[i].t);
        const auto [a, b] = stardraft::terrainrules::templateOf(tileset_, ts.terrains[i].t);
        const auto rects = stardraft::terrainrules::templateRects(tts, a, b);
        const auto [done, total] = stardraft::terrainrules::completeness(tts, ts.terrains[i].t);
        const auto f = stardraft::terrainrules::familyOf(rects, tts);
        items.push_back({widen(ts.terrains[i].t.name) + L" \x00b7 " + isomrules::familyName(f) + L" \x00b7 " + std::to_wstring(done) + L"/" + std::to_wstring(total) +
                             (f == family_ ? L"" : L"  (other family)"),
                         L"", std::to_string(i), "", -1});
    }
    if (items.empty()) return setMessage(L"No other terrain in this tileset");
    const draw::Rect at = bar_.frame();
    ListPickView pick(L"Copy tiles from", items, std::string());
    if (!runListPick(pick, {at.left, at.top + scale(30)}) || pick.result().empty()) return;
    const auto& src = ts.terrains[size_t(std::stoi(pick.result()))];
    const auto [a, b] = stardraft::terrainrules::templateOf(tileset_, src.t);
    const auto srcRects = stardraft::terrainrules::templateRects(tplTs(src.t), a, b);
    // (a role repeated in a template is numbered "edge N 1", "edge N 2": the source's n-th of that base role, else its first)
    auto base = [](const std::string& role) {
        size_t i = role.size();
        while (i > 0 && std::isdigit(static_cast<unsigned char>(role[i - 1]))) --i;
        return i > 0 && i < role.size() && role[i - 1] == ' ' ? role.substr(0, i - 1) : role;
    };
    auto nth = [](const std::string& role) {
        size_t i = role.size();
        while (i > 0 && std::isdigit(static_cast<unsigned char>(role[i - 1]))) --i;
        return i > 0 && i < role.size() && role[i - 1] == ' ' ? std::stoi(role.substr(i)) : 1;
    };
    std::map<std::string, std::vector<uint16_t>> roleGroups;  // (the source's base role -> its game groups, in order)
    for (const auto& r : srcRects) roleGroups[base(r.role)].push_back(r.group);
    std::map<uint16_t, std::array<uint16_t, 3>> srcPiece;  // (the source's game group -> its first own piece)
    for (const auto& p : src.t.pieces)
        if (stardraft::terrainrules::stateOf(p) == isomrules::PieceState::Own && !srcPiece.count(p[0])) srcPiece[p[0]] = p;
    auto& m = ts.terrains[size_t(sel_)].t;
    int copied = 0, noRole = 0, noTile = 0;
    for (const auto& r : tmpl_) {
        const auto it = roleGroups.find(base(r.role));
        if (it == roleGroups.end()) { ++noRole; continue; }
        const size_t n = size_t(std::max(1, nth(r.role)) - 1);
        const auto sp = srcPiece.find(it->second[std::min(n, it->second.size() - 1)]);
        if (sp == srcPiece.end()) { ++noTile; continue; }
        bool put = false;
        for (auto& p : m.pieces)
            if (p[0] == r.group && !put) {
                if (!copied && !remember()) return;
                p[1] = sp->second[1], p[2] = sp->second[2], put = true, ++copied;
            }
    }
    if (!copied) return setMessage(widen(src.t.name) + L": no mod tiles for these roles");
    target_ = -1;
    changed();
    setMessage(L"Copied " + std::to_wstring(copied) + L" rects from " + widen(src.t.name) + (noRole ? L"; " + std::to_wstring(noRole) + L" roles not in source" : L"") +
               (noTile ? L"; " + std::to_wstring(noTile) + L" without mod tiles" : L"") + L". Ctrl+Z undoes");
}
