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
        // (Mirror: at the right of Accept, else of Clear)
        const int half = x2 + (bw - scale(6)) / 2;
        place(cmpClear_, clear ? draw::Rect{x2, bottom - bh, sugg ? x2 + bw : half, bottom} : none);
        place(cmpAccept_, sugg ? draw::Rect{x2, base - bh, half, base} : none);
        place(cmpMirror_, sugg ? draw::Rect{half + scale(6), base - bh, x2 + bw, base} : clear ? draw::Rect{half + scale(6), bottom - bh, x2 + bw, bottom} : none);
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
                              item(L"Copy mapping", L"Ctrl+C", [this] { copyMapping(); }, own && matchMode_),
                              item(L"Paste mapping", L"Ctrl+V", [this] { pasteMapping(); }, own && matchMode_),
                              item(L"Copy tiles from\x2026", L"", [this] { copyFrom(); }, own),
                              item(L"Match by offset", L"Ctrl+Shift+M", [this] { matchByOffset(); }, own), sep,
                              item(L"Accept selected", L"Ctrl+A", [this] { acceptSuggestions(false); }, own && matchMode_),
                              item(L"Accept clear", L"Shift+Enter", [this] { acceptSuggestions(true); }, own && matchMode_),
                              item(L"Clear mapping", L"Delete", [this] { matchClear(); }, own && matchMode_),
                              item(L"Accept and fill", L"Ctrl+Enter", [this] { acceptSuggestions(false, false, true); }, own && matchMode_),
                              item(L"Match mirror", L"Ctrl+Shift+Enter", [this] { matchMirror(mirrorSource()); }, own && matchMode_),
                              item(L"Fill rect, variants and mirror", L"Ctrl+Shift+Click", [this] { fillSelected(); }, own && matchMode_),
                              check(L"Fill on Ctrl+click", L"", fillOnMatch_, [this] { toggleFillOnMatch(); }, matchMode_),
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
                                     item(L"Next flagged rect", L"F8", [this] { nextUnjoined(1); }, own && matchMode_),
                                     item(L"Previous flagged rect", L"Shift+F8", [this] { nextUnjoined(-1); }, own && matchMode_),
                                     item(L"Next group block", L"Ctrl+M", [this] { nextMyRows(); }, own), sep,
                                     item(L"Next variant", L"Ctrl+]", [this] { stepVariant(1); }, own),
                                     item(L"Previous variant", L"Ctrl+[", [this] { stepVariant(-1); }, own),
                                     item(L"Next unpaired variant", L"Ctrl+K", [this] { nextDifferingVariant(); }, own), sep,
                                     item(L"Unmapped sets\x2026", L"Ctrl+U", [this] { pickUnmappedSet(); }, matchMode_), sep,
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
                              check(L"Unmapped tiles overlay", L"", ovUnmapped_, [this] { toggleOverlay(ovUnmapped_); }, matchMode_),
                              check(L"Unjoined edges overlay", L"", ovJoins_, [this] { toggleOverlay(ovJoins_); }, matchMode_),
                              check(L"Walkability overlay", L"", ovWalk_, [this] { toggleOverlay(ovWalk_); }, matchMode_), sep, ids, cols};
    bar_.setMenus({{L"File", std::move(file)}, {L"Edit", std::move(edit)}, {L"Terrain", std::move(terrainMenu)}, {L"View", std::move(view)}});
}

void IsomRulesView::updateSuggestions() {
    updateSiblings();
    const auto* t = terrain();
    std::string key;
    if (t && matchTs_ && !matchCells_.empty()) {
        key = std::to_string(siblingsRev_) + "/" + std::to_string(t->t.id) + "/" + std::to_string(reinterpret_cast<uintptr_t>(matchTs_)) + "/";
        if (const auto* sp = searchSpace())
            for (int g : *sp) key += "s" + std::to_string(g);
        for (const auto& p : t->t.pieces) key += std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + ";";
    }
    if (key == suggKey_) return;
    const std::string shown = key.empty() ? "" : std::to_string(t->t.id) + "/" + std::to_string(reinterpret_cast<uintptr_t>(matchTs_)) + "/" + std::to_string(reinterpret_cast<uintptr_t>(tileset_.groups.data()));
    suggKey_ = key, searched_.clear(), ++suggGen_;
    if (shown != suggFor_) sugg_.clear(), altAt_.clear(), altConf_.clear(), pctCache_.clear();
    suggFor_ = shown, suggPending_ = !key.empty();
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
    std::map<uint16_t, std::vector<uint16_t>> byRect;  // (each rect's template tiles)
    for (const MatchCell& m : matchCells_)
        for (const MatchTarget& x : m.targets)
            if (sg < 0 || (x.g != sg && x.g != sg + 1)) byRect[x.g].push_back(m.v);
    std::vector<std::vector<uint16_t>> rects;
    for (auto& [g, tiles] : byRect) rects.push_back(std::move(tiles));
    auto use = [this](const std::vector<stardraft::tilematch::Suggestion>& found) {
        std::map<uint16_t, uint16_t> picked;  // (another choice picked meanwhile (Ctrl+F): it stays when it is still one)
        for (const auto& [tmpl, a] : altAt_)
            if (const auto s = sugg_.find(tmpl); s != sugg_.end()) picked[tmpl] = s->second.mod;
        sugg_.clear(), altAt_.clear(), altConf_.clear(), pctCache_.clear(), suggPending_ = false;
        for (const auto& s : found) sugg_[s.tmpl] = s;
        for (const auto& [tmpl, mod] : picked)
            for (const MatchCell& m : matchCells_)
                if (const auto s = sugg_.find(tmpl); m.v == tmpl && s != sugg_.end()) {
                    const std::vector<uint16_t> list = choicesOf(m);
                    if (const auto at = std::find(list.begin(), list.end(), mod); at != list.end() && at != list.begin()) {
                        altAt_[tmpl] = {int(at - list.begin()), list}, altConf_[tmpl] = {s->second.mod, s->second.confidence};
                        s->second.mod = mod, s->second.confidence = 0;
                    }
                    break;
                }
    };
    for (const MatchCell& m : matchCells_)  // (the ones so far stay meanwhile, but not for a tile matched now)
        if (matchMapped(m)) sugg_.erase(m.v);
    altAt_.clear(), altConf_.clear();
    auto work = std::make_shared<stardraft::tilematch::Input>(std::move(in));
    auto tmpl = tilesetCopy(*matchTs_), mod = tilesetCopy(tileset_);
    work->tmplTs = tmpl.get(), work->modTs = mod.get();
    background([this, work, tmpl, mod, use, siblings = siblings_, rects = std::move(rects), gen = int(suggGen_)] {
        if (gen != suggGen_) return;  // (a newer one comes after it)
        auto found = std::make_shared<std::vector<stardraft::tilematch::Suggestion>>(stardraft::tilematch::suggest(*work));
        // (as another terrain of the border has them: sure, the suggestion so far its first alternative)
        if (auto by = siblings.empty() ? std::map<uint16_t, uint16_t>() : stardraft::tilematch::bySiblings(*mod, siblings, work->known, rects); !by.empty()) {
            std::set<uint16_t> taken;
            for (const auto& [t, v] : by) taken.insert(v);
            found->erase(std::remove_if(found->begin(), found->end(), [&](const auto& s) { return !by.count(s.tmpl) && taken.count(s.mod); }), found->end());
            for (auto& s : *found)
                if (const auto it = by.find(s.tmpl); it != by.end()) {
                    if (s.mod != it->second) s.alts.insert(s.alts.begin(), s.mod), s.mod = it->second;
                    s.alts.erase(std::remove(s.alts.begin(), s.alts.end(), s.mod), s.alts.end());
                    s.confidence = kBySibling, by.erase(it);
                }
            for (const auto& [t, v] : by)
                if (!work->known.count(t)) found->push_back({t, v, 0, kBySibling, {}});
        }
        foreground([this, found, use, gen] {
            if (gen != suggGen_) return;
            use(*found), invalidate();
        });
    });
}

std::shared_ptr<const stardraft::Tileset> IsomRulesView::tilesetCopy(const stardraft::Tileset& t) {
    auto& c = tilesetCopies_[t.groups.data()];
    if (!c) {
        if (tilesetCopies_.size() > 3) {  // (an earlier tileset's: gone)
            tilesetCopies_.clear();
            return tilesetCopy(t);
        }
        c = std::make_shared<const stardraft::Tileset>(t);
    }
    return c;
}

// The other terrains made from the shown one's game border, in every tileset of the file, each its mod tiles at the
// border's tiles. Made on the worker (it loads their tilesets the first time); the suggestions and the fill ask again then.
void IsomRulesView::updateSiblings() {
    const auto* t = terrain();
    std::string key;
    std::vector<std::pair<int, stardraft::terrainrules::Terrain>> of;
    if (t && t->baseEra >= 0) {
        key = std::to_string(era()) + "/" + std::to_string(t->t.id) + "/" + std::to_string(reinterpret_cast<uintptr_t>(tileset_.groups.data()));
        for (const auto& ts : doc_.tilesets)
            for (const auto& o : ts.terrains) {
                if (o.t.variantOf || (ts.era == era() && o.t.id == t->t.id) || o.baseEra != t->baseEra || o.baseGround != t->baseGround || o.baseTerrain != t->baseTerrain) continue;
                of.push_back({int(ts.era), o});
                uint64_t h = 1469598103934665603ull;
                for (const auto& p : o.t.pieces)
                    for (uint16_t x : p) h = (h ^ x) * 1099511628211ull;
                key += ";" + std::to_string(int(ts.era)) + "," + std::to_string(o.t.id) + "," + std::to_string(h);
            }
    }
    if (key == siblingsKey_) return;
    siblingsKey_ = key, siblings_.clear(), ++siblingsRev_;
    if (of.empty()) return;
    background([this, key, of = std::move(of), here = int(era()), own = tilesetCopy(tileset_), cache = siblingTs_, be = t->baseEra, bg = t->baseGround, bt = t->baseTerrain] {
        // (plain: the game's tile groups only, as tplTs)
        auto load = [&](int e, bool plain) -> std::shared_ptr<const stardraft::Tileset> {
            if (e == here && !plain) return own;
            auto& c = (*cache)[{e, plain}];
            if (c) return c;
            auto ts = std::make_shared<stardraft::Tileset>();
            std::string err;
            if (!loadTileset(*ts, e, true, err) || ts->groups.empty()) return nullptr;
            if (plain) {
                if (const size_t n = gameGroups(e); n && n < ts->groups.size()) ts->groups.resize(n);
                ts->modTerrains.clear();
            }
            return c = ts;
        };
        auto found = std::make_shared<std::vector<stardraft::tilematch::Sibling>>();
        if (const auto base = load(be, true)) {
            const auto baseRects = stardraft::terrainrules::templateRects(*base, bg, bt);
            for (const auto& [e, o] : of) {
                const auto ts = load(e, false);
                const auto tpl = o.t.foreign() ? load(o.t.templateEra & 7, true) : ts;
                if (!ts || !tpl) continue;
                const auto [g0, t0] = stardraft::terrainrules::templateOf(*ts, o.t);
                stardraft::tilematch::Sibling s{ts, {}};
                for (const auto& [g, b] : baseRectsOf(stardraft::terrainrules::templateRects(*tpl, g0, t0), baseRects)) {
                    std::vector<int> subs;  // (the variants: the base group's subtiles with a picture, as matchLayout)
                    for (int k = 0; k < 16; ++k)
                        if (base->megatileFor(uint16_t(b * 16 + k)) > 0) subs.push_back(k);
                    const std::vector<int> cells = cellsIn(&o, g, int(subs.size()));
                    for (size_t k = 0; k < subs.size() && k < cells.size(); ++k)
                        for (int h = 0; cells[k] >= 0 && h < 2; ++h)
                            if (const uint16_t v = o.t.pieces[size_t(cells[k])][size_t(1 + h)]; !isomrules::nullHalf(v)) s.tiles[uint16_t((b + h) * 16 + subs[k])] = v;
                }
                if (!s.tiles.empty()) found->push_back(std::move(s));
            }
        }
        foreground([this, key, found] {
            if (key == siblingsKey_) siblings_ = std::move(*found), ++siblingsRev_, invalidate();
        });
    });
}

stardraft::tilejoin::Known IsomRulesView::knownPairs() const {
    stardraft::tilejoin::Known by;
    if (const auto* t = terrain()) {
        const int sg = insideGroup(t->t);
        for (const auto& p : t->t.pieces)
            if (stardraft::terrainrules::stateOf(p) == isomrules::PieceState::Own && p[0] != sg && p[0] != sg + 1) by[p[0]].push_back({p[1], p[2]});
    }
    return by;
}

std::map<uint16_t, uint16_t> IsomRulesView::mirrorRects() const {
    std::map<uint16_t, uint16_t> out;
    std::map<std::string, std::vector<uint16_t>> by;  // (rects with one shape: the n-th to the n-th)
    for (const auto& r : tmpl_) by[r.shape].push_back(r.group);
    for (const auto& [shape, groups] : by) {
        const auto o = by.find(stardraft::tilejoin::mirrorShape(shape));
        if (o == by.end()) continue;
        for (size_t i = 0; i < std::min(groups.size(), o->second.size()); ++i) out[groups[i]] = o->second[i];
    }
    // (the rest: the game puts one of the two at more places; the ones with the most places in common, each the other's)
    auto places = [](const std::string& s) {
        std::set<std::string> p;
        std::stringstream in(s.substr(0, s.find('/')));
        for (std::string one; std::getline(in, one, ',');) p.insert(one);
        return p;
    };
    auto nearest = [&](const auto& r) {
        const std::string mine = stardraft::tilejoin::mirrorShape(r.shape);
        const std::set<std::string> want = places(mine);
        const std::remove_cvref_t<decltype(r)>* best = nullptr;
        float high = 0.3f;
        for (const auto& o : tmpl_) {
            if (&o == &r || out.count(o.group) || o.row != r.row) continue;
            const std::set<std::string> has = places(o.shape);
            const auto common = std::count_if(has.begin(), has.end(), [&](const std::string& p) { return want.count(p) > 0; });
            const float share = float(common) / float(std::max<size_t>(1, has.size() + want.size() - size_t(common)));
            if (share > high) high = share, best = &o;
        }
        return best;
    };
    std::vector<std::pair<uint16_t, uint16_t>> more;
    for (const auto& r : tmpl_)
        if (!out.count(r.group))
            if (const auto* o = nearest(r); o && nearest(*o) == &r) more.push_back({r.group, o->group});
    out.insert(more.begin(), more.end());
    return out;
}

IsomRulesView::MatchPuts IsomRulesView::fillOf(const MatchTarget& x, uint16_t v,
                                               const stardraft::tilejoin::Known& known, bool siblings) const {
    namespace tj = stardraft::tilejoin;
    MatchPuts out;
    const auto* t = terrain();
    if (!t) return out;
    auto put = [&](uint16_t g, const std::vector<tj::Pair>& pairs) {  // (pairs[0]: x's variant's)
        const int n = vanillaVariants(g), size = int(pairs.size());
        for (int k = 0; k < n; ++k) {
            const tj::Pair& p = pairs[size_t(((k - x.k) % size + size) % size)];
            for (int h = 0; h < 2; ++h) out.push_back({{g, k, h}, p[size_t(h)]});
        }
    };
    if (const int sg = insideGroup(t->t); sg >= 0 && (x.g == sg || x.g == sg + 1)) {  // (the inside: both tile groups, each tile a variant)
        const bool second = (x.g == sg + 1) != (x.h == 1);  // (v is of the inside's second tile group)
        const std::vector<tj::Pair> pairs = tj::variantsAt(tileset_, v, second ? 1 : 0, {});
        if (pairs.empty()) return out;
        std::vector<tj::Pair> back = pairs;
        for (tj::Pair& p : back) std::swap(p[0], p[1]);
        put(uint16_t(sg), pairs), put(uint16_t(sg + 1), back);
        return out;
    }
    // As another terrain of the same template has them, a step from its tiles, when the pictures there are the same art.
    const int sgOf = insideGroup(t->t);
    if (siblings)
        if (MatchPuts as = fillAsSibling(x, v); !as.empty()) return as;
    const std::vector<uint16_t> ground = groundTilesOf(*t);
    const bool solid = std::any_of(t->t.pieces.begin(), t->t.pieces.end(), [&](const auto& p) { return (p[0] == sgOf || p[0] == sgOf + 1) && (p[1] == v || p[2] == v); }) ||
                       std::find(ground.begin(), ground.end(), v) != ground.end();  // (a rect all of the inside or the ground: the game's layout, its mirror the same)
    const auto mirrors = mirrorRects();
    const auto m = mirrors.find(x.g);
    std::set<uint16_t> own{x.g};
    if (m != mirrors.end()) own.insert(m->second);
    const tj::Layout l = solid ? tj::Layout{} : tj::layoutAt(tileset_, v, x.h, known, own);
    const std::vector<tj::Pair> pairs = tj::variantsAt(tileset_, v, x.h, l);
    if (pairs.empty()) return out;
    put(x.g, pairs);
    if (m == mirrors.end() || m->second == x.g) return out;
    tj::Pair q{0, 0};
    if (solid) q = pairs[0];
    else if (l.packed) {
        uint16_t shape[2] = {};  // (the template's mirrored rect, the same variant)
        for (const MatchCell& c : matchCells_)
            for (const MatchTarget& o : c.targets)
                if (o.g == m->second && o.k == x.k) shape[size_t(o.h)] = c.v;
        q = tj::mirrorAt(tileset_, pairs[0], l, [&](tj::Pair p) {
            return !matchTs_ ? 0.f : (stardraft::tilematch::pixelMatch(*matchTs_, shape[0], tileset_, p[0]) + stardraft::tilematch::pixelMatch(*matchTs_, shape[1], tileset_, p[1])) / 2;
        });
    }
    else if (const int left = int(pairs[0][0]) + 16 * (int(m->second) - int(x.g)); left > 15 && left + 16 < int(tileset_.groups.size()) * 16)  // (the game's layout: as far as in the template)
        q = {uint16_t(left), uint16_t(left + 16)};
    if (!q[0]) return out;
    if (const std::vector<tj::Pair> other = tj::variantsAt(tileset_, q[0], 0, l); !other.empty()) put(m->second, other);
    return out;
}

IsomRulesView::MatchPuts IsomRulesView::fillAsSibling(const MatchTarget& x, uint16_t v) const {
    MatchPuts best;
    float high = stardraft::tilematch::kSameArt;  // (less alike: other art)
    if (!terrain()) return best;
    std::map<std::array<int, 3>, uint16_t> tmplOf;  // (a half -> its template tile)
    for (const MatchCell& c : matchCells_)
        for (const MatchTarget& o : c.targets) tmplOf[{o.g, o.k, o.h}] = c.v;
    const auto mirrors = mirrorRects();
    const auto m = mirrors.find(x.g);
    std::vector<uint16_t> rects{x.g};
    if (m != mirrors.end() && m->second != x.g) rects.push_back(m->second);
    std::set<std::vector<int>> tried;  // (terrains with the same steps: once)
    for (const auto& o : siblings_) {
        auto half = [&](uint16_t g, int k, int h) {
            const auto at = tmplOf.find({g, k, h});
            const auto is = at == tmplOf.end() ? o.tiles.end() : o.tiles.find(at->second);
            return is == o.tiles.end() ? uint16_t(0) : is->second;
        };
        const uint16_t from = half(x.g, x.k, x.h);
        if (isomrules::nullHalf(from) || ((from ^ v) & 1)) continue;
        MatchPuts puts;
        std::vector<int> steps;
        std::vector<uint16_t> was;
        bool ok = true;
        for (uint16_t g : rects)
            for (int k = 0; ok && k < vanillaVariants(g); ++k)
                for (int h = 0; h < 2; ++h) {
                    const uint16_t a = half(g, k, h);
                    const int b = int(a) + int(v) - int(from);
                    if (isomrules::nullHalf(a) || b < 16 || b >= int(tileset_.groups.size()) * 16 || tileset_.megatileFor(uint16_t(b)) <= 0) { ok = false; break; }
                    steps.push_back(int(a) - int(from)), was.push_back(a), puts.push_back({{g, k, h}, uint16_t(b)});
                }
        if (!ok || puts.size() < 2 || !tried.insert(steps).second) continue;
        std::map<std::pair<uint16_t, uint16_t>, float> alike;
        for (size_t i = 0; i < puts.size(); ++i)
            if (const auto [it, fresh] = alike.try_emplace({was[i], puts[i].second}, 0.f); fresh) it->second = stardraft::tilematch::pixelMatch(*o.ts, was[i], tileset_, puts[i].second);
        float mean = 0;
        for (const auto& [k, a] : alike) mean += a / float(alike.size());
        if (mean > high) high = mean, best = std::move(puts);
    }
    return best;
}

IsomRulesView::MatchPuts IsomRulesView::openFill(const MatchPuts& from, bool mirror) const {
    MatchPuts out;
    const auto known = knownPairs();
    const auto mirrors = mirrorRects();
    const int sg = terrain() ? insideGroup(terrain()->t) : -1;
    if (mirror) {
        std::map<uint16_t, MatchPuts> fills;  // (a rect's fill: the next tile of that rect takes it too when it has that tile)
        auto in = [](const MatchPuts& all, const MatchTarget& x) {
            const auto it = std::find_if(all.begin(), all.end(), [&](const auto& p) { return p.first.g == x.g && p.first.k == x.k && p.first.h == x.h; });
            return it == all.end() ? uint16_t(0) : it->second;
        };
        for (const auto& [x, v] : from) {
            const auto m = mirrors.find(x.g);
            if (m == mirrors.end()) continue;
            const MatchTarget to{m->second, x.k, 1 - x.h};
            if (!isomrules::nullHalf(matchTile(to)) || !isomrules::nullHalf(in(out, to))) continue;
            MatchPuts& fill = fills[x.g];
            if (in(fill, x) != v) fill = fillOf(x, v, known);
            if (const uint16_t w = in(fill, to); !isomrules::nullHalf(w)) out.push_back({to, w});
        }
        return out;
    }
    // (open: no tile, or one that an earlier fill put in: in the clicked tile's own rect, and in its mirror while no tile
    // there is the user's)
    std::map<uint16_t, bool> own;  // (a rect with a tile of the user's)
    auto byHand = [&](uint16_t g) {
        const auto [it, fresh] = own.try_emplace(g, false);
        for (int k = 0, n = fresh ? vanillaVariants(g) : 0; k < n && !it->second; ++k)
            for (int h = 0; h < 2; ++h) it->second = it->second || (!isomrules::nullHalf(matchTile({g, k, h})) && !isFilled({g, k, h}));
        return it->second;
    };
    auto isOpen = [&](const MatchTarget& x, uint16_t rect) {
        return isomrules::nullHalf(matchTile(x)) || (isFilled(x) && (x.g == rect || !byHand(x.g)));
    };
    std::set<std::array<int, 3>> put;  // (the halves that have one now)
    std::map<uint16_t, bool> full;     // (a rect whose halves all have a tile)
    auto isFull = [&](uint16_t g) {
        const auto [it, fresh] = full.try_emplace(g, true);
        if (fresh || !it->second) {
            it->second = true;
            for (int k = 0, n = vanillaVariants(g); it->second && k < n; ++k)
                for (int h = 0; h < 2; ++h)
                    if (!put.count({g, k, h}) && (isomrules::nullHalf(matchTile({g, k, h})) || isFilled({g, k, h}))) it->second = false;
        }
        return it->second;
    };
    for (const auto& [x, v] : from) {
        const bool inside = sg >= 0 && (x.g == sg || x.g == sg + 1);
        const auto m = mirrors.find(x.g);
        const uint16_t other = inside ? uint16_t(2 * sg + 1 - x.g) : m == mirrors.end() ? x.g : m->second;
        if (isFull(x.g) && isFull(other)) continue;  // (nothing left to fill)
        for (const auto& p : fillOf(x, v, known))
            if (isOpen(p.first, x.g) && put.insert({p.first.g, p.first.k, p.first.h}).second && matchTile(p.first) != p.second) out.push_back(p);
    }
    return out;
}

void IsomRulesView::matchMirror(const CellPuts& puts, Mirror from) {
    if (!matchMode_ || sel_ < 0 || sel_ >= int(rules().terrains.size())) return;
    if (puts.empty()) return setMessage(matchSelOn_ ? noSuggestion(L"No match or suggestion in the selection") : L"No tile selected");
    const auto mirrors = mirrorRects();
    const bool any = std::any_of(puts.begin(), puts.end(), [&](const auto& p) {
        return std::any_of(p.first->targets.begin(), p.first->targets.end(), [&](const MatchTarget& x) { return mirrors.count(x.g) > 0; });
    });
    const int fromRow = matchSelTop() + matchSelRows() - 1, fromCol = matchSelLeft() + matchSelCols() - 1;
    int fresh = 0;  // (tiles that were not this tile before)
    for (const auto& [m, v] : puts) fresh += !(from == Mirror::Selected && matchAny(*m)) && std::any_of(m->targets.begin(), m->targets.end(), [&, v = v](const MatchTarget& x) { return matchTile(x) != v; }) ? 1 : 0;
    const auto redo = redo_;
    if (!remember()) return;
    const int n = putAll(puts, false, from);
    const std::wstring none = any ? L"mirror already matched or not found" : L"no mirrored rect";
    if (!n && !fresh) {  // (nothing changed: no undo step)
        undo_.pop_back(), redo_ = redo;
        return setMessage(any ? L"Mirror already matched or not found" : L"No mirrored rect");
    }
    target_ = -1;
    changed();
    updateSuggestions();
    if (fresh) selectNextSuggestion(fromRow, fromCol);
    setMessage((fresh ? L"Matched " + std::to_wstring(fresh) + L", " : std::wstring()) + (n ? L"mirrored " + std::to_wstring(n) : none) + L". Ctrl+Z: undo." + suggestionHint());
    invalidate();
}

int IsomRulesView::matchFill(const MatchPuts& from, bool mirror) {
    int n = 0;
    for (const auto& [x, v] : openFill(from, mirror)) {  // (each half once)
        if (mirror && !isomrules::nullHalf(matchTile(x))) continue;
        matchPutHalf(x, v), ++n;
        if (!mirror) filled_[terrain()->t.id][{x.g, x.k, x.h}] = v;
    }
    return n;
}

void IsomRulesView::fillSelected() {
    if (!matchMode_ || !matchSelOn_ || sel_ < 0 || sel_ >= int(rules().terrains.size())) return setMessage(L"No tile selected");
    MatchPuts from;
    for (const MatchCell& m : matchCells_)
        if (matchInSel(m.row, m.col))
            for (const MatchTarget& x : m.targets)
                if (const uint16_t v = matchTile(x); !isomrules::nullHalf(v)) from.push_back({x, v});
    if (from.empty()) return setMessage(L"Nothing mapped in the selection");
    if (openFill(from).empty()) return setMessage(L"Nothing to fill");
    if (!remember()) return;
    const int n = matchFill(from);
    target_ = -1;
    changed();
    updateSuggestions();
    setMessage(L"Filled " + std::to_wstring(n) + L". Ctrl+Z: undo." + suggestionHint());
    invalidate();
}

std::vector<uint16_t> IsomRulesView::groundTilesOf(const stardraft::terrainrules::Terrain& t) const {
    std::vector<uint16_t> out;
    if (const auto* rs = rulesOrNull())
        for (const auto& o : rs->terrains)
            if (o.t.id == t.t.ground) {  // (a terrain of the rules: its inside)
                const int g = insideGroup(o.t);
                for (const auto& p : o.t.pieces)
                    if (p[0] == g || p[0] == g + 1)
                        for (size_t h = 1; h < 3; ++h)
                            if (!isomrules::nullHalf(p[h])) out.push_back(p[h]);
                return out;
            }
    if (const int g = stardraft::solidTileGroup(tileset_, t.t.ground); g >= 0)
        for (int v = g * 16; v < (g + 2) * 16; ++v)
            if (tileset_.megatileFor(uint16_t(v)) > 0) out.push_back(uint16_t(v));
    return out;
}

void IsomRulesView::updateBadJoins() {
    const auto* t = terrain();
    std::string key;
    if (t) {
        key = std::to_string(t->t.id) + "/" + std::to_string(placesRev_) + "/" + std::to_string(places_.size()) + "/" + std::to_string(reinterpret_cast<uintptr_t>(matchTs_ ? matchTs_->groups.data() : nullptr)) + "/" + std::to_string(matchCells_.size()) + "/";
        for (const auto& p : t->t.pieces) key += std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + ";";
    }
    if (key == badJoinsKey_) return;
    updateOffHeight();
    badJoinsKey_ = key, badJoins_.clear(), badRects_.clear(), badAt_ = -1, joinsKnown_ = joinsInside_ = false;
    if (!t || places_.empty()) return;
    using stardraft::tilejoin::Pair;
    std::map<uint16_t, std::vector<Pair>> known;  // (the rects with both tiles, each its variants)
    std::vector<uint16_t> insideTiles;
    std::vector<Pair> groundPairs;
    const std::vector<uint16_t> groundTiles = groundTilesOf(*t);
    const int sg = insideGroup(t->t);
    for (const auto& p : t->t.pieces) {
        if (isomrules::nullHalf(p[1]) || isomrules::nullHalf(p[2])) continue;
        known[p[0]].push_back({p[1], p[2]});
        if (p[0] == sg || p[0] == sg + 1) insideTiles.push_back(p[1]), insideTiles.push_back(p[2]);
    }
    for (uint16_t v : groundTiles)
        if (!(v & 16) && std::find(groundTiles.begin(), groundTiles.end(), uint16_t(v + 16)) != groundTiles.end()) groundPairs.push_back({v, uint16_t(v + 16)});
    joinsInside_ = !insideTiles.empty();
    stardraft::tilejoin::Edges edges(tileset_, insideTiles, groundTiles);
    if (!edges.ok()) return;
    joinsKnown_ = true;
    // (each two rects that meet on the canvas, by all their variants: once)
    std::map<std::array<uint16_t, 3>, bool> bad;
    auto pairsOf = [&](uint16_t g) -> const std::vector<Pair>* {
        if (g == stardraft::tilejoin::kGround) return groundPairs.empty() ? nullptr : &groundPairs;
        const auto it = known.find(g);
        return it == known.end() ? nullptr : &it->second;
    };
    auto unjoined = [&](uint16_t a, uint16_t b, bool down) {
        const auto [it, fresh] = bad.try_emplace({a, b, uint16_t(down)}, false);
        if (fresh)
            if (const auto *p = pairsOf(a), *q = pairsOf(b); p && q) it->second = edges.mismatch(*p, *q, down) >= stardraft::tilejoin::Edges::kBad;
        return it->second;
    };
    std::map<std::pair<int, int>, uint16_t> at;
    std::set<std::pair<int, int>> taken;
    for (const Place& p : places_) {
        taken.insert({p.tx, p.ty}), taken.insert({p.tx + 1, p.ty});
        if (p.piece >= 0 && p.piece < int(t->t.pieces.size())) at[{p.tx, p.ty}] = t->t.pieces[size_t(p.piece)][0];
    }
    auto rectAt = [&](int x, int y) {  // (0: off the canvas, or another terrain's)
        if (const auto it = at.find({x, y}); it != at.end()) return it->second;
        const bool in = x >= crop_.left && x + 1 < crop_.right && y >= crop_.top && y < crop_.bottom;
        return in && !taken.count({x, y}) && !taken.count({x + 1, y}) ? stardraft::tilejoin::kGround : uint16_t(0);
    };
    for (const auto& [xy, g] : at) {
        const auto [x, y] = xy;
        if (const uint16_t o = rectAt(x + 2, y); o && unjoined(g, o, false)) badJoins_.push_back({x + 1, y, false});
        if (const uint16_t o = rectAt(x, y + 1); o && unjoined(g, o, true)) badJoins_.push_back({x, y, true}), badJoins_.push_back({x + 1, y, true});
        if (rectAt(x - 2, y) == stardraft::tilejoin::kGround && unjoined(stardraft::tilejoin::kGround, g, false)) badJoins_.push_back({x - 1, y, false});
        if (rectAt(x, y - 1) == stardraft::tilejoin::kGround && unjoined(stardraft::tilejoin::kGround, g, true)) badJoins_.push_back({x, y - 1, true}), badJoins_.push_back({x + 1, y - 1, true});
    }
    // The rects that explain them: the one with the most bad edges, then the most of the rest, until none is left.
    std::vector<std::array<uint16_t, 3>> left;
    for (const auto& [e, b] : bad)
        if (b) left.push_back(e);
    while (!left.empty()) {
        std::map<uint16_t, int> count;
        for (const auto& e : left)
            for (size_t s = 0; s < (e[0] == e[1] ? 1u : 2u); ++s)
                if (e[s] != stardraft::tilejoin::kGround) ++count[e[s]];
        const auto worst = std::max_element(count.begin(), count.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
        if (worst == count.end()) break;
        const auto [g, n] = *worst;
        badRects_.push_back({g, n});
        left.erase(std::remove_if(left.begin(), left.end(), [g = g](const auto& e) { return e[0] == g || e[1] == g; }), left.end());
    }
}

// The mod's tiles against the template's, moved by as many heights as the Border is from the template's ground.
void IsomRulesView::updateOffHeight() {
    offHeight_.clear();
    const auto* t = terrain();
    // (a wall's or a cliff's set can have heights of its own)
    if (!t || !matchTs_ || matchCells_.empty() || family_ == isomrules::Family::Wall || family_ == isomrules::Family::Cliff) return;
    const bool other = baseApart(*t);
    const int under = stardraft::solidTileGroup(*matchTs_, other ? t->baseGround : tmplPair_.first);
    const std::vector<uint16_t> ground = groundTilesOf(*t);
    if (under < 0 || ground.empty()) return;
    const int from = stardraft::tilesets::levelOf(*matchTs_, uint16_t(under * 16)), to = stardraft::tilesets::levelOf(tileset_, ground.front());
    if (!from || !to) return;
    std::map<uint16_t, int> count;
    for (const MatchCell& m : matchCells_)
        for (const MatchTarget& x : m.targets)
            if (const uint16_t v = matchTile(x); !isomrules::nullHalf(v) && heightsApart(m.v, v, to - from) >= 12) ++count[x.g];
    offHeight_.assign(count.begin(), count.end());
}

void IsomRulesView::pickUnmappedSet() {
    if (loading_) return setMessage(L"Tileset loading");
    std::set<int> mapped;
    std::vector<std::vector<uint16_t>> solids;
    std::vector<std::wstring> names;
    if (const IsomTerrainTable* game = IsomTerrainTable::forEra(uint16_t(era())))
        for (uint16_t i = 1; i <= game->terrainCount(); ++i)
            if (const int g = game->isTerrain(i) ? stardraft::solidTileGroup(tileset_, i) : -1; g >= 0) {
                solids.emplace_back(), names.push_back(widen(game->terrainName(i)));
                for (int v = g * 16; v < (g + 2) * 16; ++v)
                    if (tileset_.megatileFor(uint16_t(v)) > 0) solids.back().push_back(uint16_t(v));
            }
    for (const auto& o : rules().terrains) {
        const int g = insideGroup(o.t);
        std::vector<uint16_t> inside;
        for (const auto& p : o.t.pieces)
            for (size_t h = 1; h < 3; ++h) {
                if (isomrules::nullHalf(p[h])) continue;
                mapped.insert(p[h] >> 4);
                if (p[0] == g || p[0] == g + 1) inside.push_back(p[h]);
            }
        if (!inside.empty() && !o.t.variantOf) solids.push_back(std::move(inside)), names.push_back(widen(o.t.name));
    }
    const auto sets = stardraft::tilesets::unmappedSets(tileset_, int(gameGroups(era())), mapped, solids);
    static const wchar_t* const kLevels[4] = {L"", L" \x00b7 low", L" \x00b7 middle", L" \x00b7 high"};
    std::vector<ListPickItem> items;
    for (const auto& s : sets) {
        const std::wstring label = std::to_wstring(s.first) + L"\x2013" + std::to_wstring(s.last) + kLevels[s.level] + L" \x00b7 " + names[size_t(s.solids[0])] + L", " + names[size_t(s.solids[1])];
        items.push_back({label, L"", std::to_string(s.first), "", -1});
        if (gSettingsOff) std::printf("unmapped set: %s\n", narrow(label).c_str());
    }
    if (items.empty()) return setMessage(L"No unmapped sets");
    const draw::Rect at = bar_.frame();
    ListPickView pick(L"Unmapped sets", items, std::string());
    if (!runListPick(pick, {at.left, at.top + scale(30)}) || pick.result().empty()) return;
    if (palMine_) togglePalMine();
    goneTo_ = true, showRow(std::stoi(pick.result()), -1);
}

// F8: the rects with unjoined edges, then the ones at another height.
void IsomRulesView::nextUnjoined(int step) {
    const auto* t = terrain();
    if (!t || !matchMode_) return;
    if (building_) return setMessage(L"Canvas loading");
    updateBadJoins();
    if (!offHeight_.empty()) {
        const int joins = int(badRects_.size()), n = joins + int(offHeight_.size());
        const int at = badAt_ < 0 ? (step > 0 ? 0 : n - 1) : (badAt_ + step + n) % n;
        if (at >= joins) {
            badAt_ = at;
            const uint16_t g = offHeight_[size_t(at - joins)].first;
            if (const int pi = matchPiece(g, 0); pi >= 0) selectTemplateOf(pi, 0);
            return setMessage(L"Another height " + std::to_wstring(at - joins + 1) + L"/" + std::to_wstring(n - joins) + L": rect " + std::to_wstring(g));
        }
        badAt_ = at - step;  // (an unjoined one: below)
        if (badAt_ < 0 || badAt_ >= joins) badAt_ = -1;
    }
    if (badRects_.empty()) return setMessage(joinsKnown_ ? L"No unjoined edges" : !joinsInside_ ? L"Unjoined edges: match an inside tile first" : L"Unjoined edges: the terrain and its ground look too alike to tell");
    const int n = int(badRects_.size());
    badAt_ = badAt_ < 0 ? (step > 0 ? 0 : n - 1) : (badAt_ + step + n) % n;
    const auto [g, edges] = badRects_[size_t(badAt_)];
    if (const int pi = matchPiece(g, 0); pi >= 0) selectTemplateOf(pi, 0);
    std::wstring role = L"rect " + std::to_wstring(g);
    for (const auto& r : tmpl_)
        if (r.group == g) role = isomrules::titleCase(widen(r.role));
    setMessage(L"Unjoined " + std::to_wstring(badAt_ + 1) + L"/" + std::to_wstring(n) + L": " + role + L", " + std::to_wstring(edges) + (edges == 1 ? L" edge" : L" edges"));
}

void IsomRulesView::updatePreview() {
    std::string key;
    if (matchHoverRow_ >= 0 && matchHoverAt_.y >= 0) {  // (Mod tiles can scroll under a still mouse)
        matchHoverRow_ = (matchHoverAt_.y - palette_.top + palScroll_) / std::max(1, palCell());
        if (matchHoverRow_ >= palRowCount()) matchHoverRow_ = matchHoverCol_ = -1;
    }
    const bool mirror = mirrorHover_ && cmpMirror_.frame().width() > 0;  // (the mouse on Mirror)
    const bool on = matchMode_ && matchSelOn_ && (mirror || (matchCtrl_ && matchHoverRow_ >= 0)) && !loading_ && sel_ >= 0 && sel_ < int(rules().terrains.size());
    if (on) {
        key = (mirror ? "m" : "") + std::to_string(matchHoverRow_) + "," + std::to_string(matchHoverCol_) + "," + std::to_string(matchShift_ || fillOnMatch_) + "," + std::to_string(matchSelTop()) + "," + std::to_string(matchSelLeft()) + "," +
              std::to_string(matchSelRows()) + "," + std::to_string(matchSelCols()) + "," + std::to_string(palMine_) + std::to_string(wide_) + "/" + std::to_string(siblingsRev_) + "/" + std::to_string(sel_) + "/";
        for (const auto& p : terrain()->t.pieces) key += std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + ";";
        if (mirror)  // (its suggestions: they change on their own)
            for (const auto& [m, v] : mirrorSource()) key += std::to_string(m->v) + "=" + std::to_string(v) + ";";
    }
    if (key == previewKey_) return;
    previewKey_ = key, previewTiles_.clear(), previewHalves_.clear();
    if (!on) return;
    // (the click itself, on the terrain as it is, taken back: the preview is what it does)
    const CellPuts puts = mirror ? mirrorSource() : stampPuts(matchHoverRow_, matchHoverCol_);
    if (puts.empty()) return;
    auto& t = rules().terrains[size_t(sel_)].t;
    const auto before = t;
    const auto filled = filled_;
    std::map<const MatchCell*, uint16_t> was;
    for (const MatchCell& m : matchCells_)
        if (!m.targets.empty()) was[&m] = matchTile(m.targets.front());
    std::map<const MatchTarget*, int> pieceOf;
    for (const MatchCell& m : matchCells_)
        for (const MatchTarget& x : m.targets) pieceOf[&x] = matchPiece(x.g, x.k);
    putAll(puts, !mirror && (matchShift_ || fillOnMatch_), mirror ? Mirror::Selected : Mirror::No);
    for (const MatchCell& m : matchCells_)
        for (const MatchTarget& x : m.targets) {
            const uint16_t v = matchTile(x);
            if (isomrules::nullHalf(v)) continue;
            const bool stamped = std::any_of(puts.begin(), puts.end(), [&](const auto& p) { return p.first == &m; });
            if ((!stamped || mirror) && was[&m] == v) continue;
            previewTiles_[m.v] = v;
            if (const int pi = pieceOf[&x]; pi >= 0) previewHalves_[{pi, x.h}] = v;
        }
    t = before, filled_ = filled;
}

// One line a template tile: its group.subtile, a tab, the mod tile's ("-": none).
std::string IsomRulesView::mappingText(bool selection) const {
    std::string out;
    auto tile = [](uint16_t v) { return std::to_string(v >> 4) + "." + std::to_string(v & 15); };
    for (const MatchCell& m : matchCells_) {
        if ((selection && !matchInSel(m.row, m.col)) || m.targets.empty()) continue;
        uint16_t v = matchTile(m.targets.front());
        for (const MatchTarget& x : m.targets)
            if (isomrules::nullHalf(v)) v = matchTile(x);
        out += tile(m.v) + "\t" + (isomrules::nullHalf(v) ? "-" : tile(v)) + "\n";
    }
    return out;
}

void IsomRulesView::copyMapping() {
    if (!matchMode_ || !terrain() || matchCells_.empty() || !host()) return setMessage(L"Select a terrain first");
    const bool block = matchSelOn_ && matchSelRows() * matchSelCols() > 1;  // (a block selected: its tiles, else all)
    const std::string text = mappingText(block);
    host()->setClipboardText(text);
    setMessage(L"Copied " + std::to_wstring(std::count(text.begin(), text.end(), '\n')) + (block ? L" selected tiles as text" : L" tiles as text"));
}

int IsomRulesView::pasteText(const std::string& text, int& skipped) {
    skipped = 0;
    std::map<uint16_t, const MatchCell*> cells;
    for (const MatchCell& m : matchCells_) cells[m.v] = &m;
    std::vector<std::pair<const MatchCell*, int>> puts;  // (-1: none)
    std::stringstream in(text);
    for (std::string line; std::getline(in, line);) {
        int g = 0, s = 0, mg = 0, ms = 0, at = 0;
        if (std::sscanf(line.c_str(), " %d.%d%n", &g, &s, &at) != 2) {
            skipped += line.find_first_not_of(" \t\r") != std::string::npos;
            continue;
        }
        const size_t to = line.find_first_not_of(" \t,;", size_t(at));
        const std::string mod = to == std::string::npos ? "" : line.substr(to);
        const auto c = g >= 0 && g < 4096 && s >= 0 && s < 16 ? cells.find(uint16_t(g * 16 + s)) : cells.end();
        if (c == cells.end()) ++skipped;
        else if (!mod.empty() && mod[0] == '-') puts.push_back({c->second, -1});
        else if (std::sscanf(mod.c_str(), "%d.%d", &mg, &ms) == 2 && mg >= 0 && mg < int(std::min<size_t>(4096, tileset_.groups.size())) && ms >= 0 && ms < 16 &&
                 tileset_.megatileFor(uint16_t(mg * 16 + ms)) > 0)
            puts.push_back({c->second, mg * 16 + ms});
        else ++skipped;
    }
    if (puts.empty()) return -1;
    for (const auto& [m, v] : puts)
        for (const MatchTarget& x : m->targets)
            if (v >= 0) matchPutHalf(x, uint16_t(v));
            else if (matchPiece(x.g, x.k) >= 0) matchPutHalf(x, uint16_t(x.h));  // (the null tile's subtiles: 0 left, 1 right)
    return int(puts.size());
}

void IsomRulesView::pasteMapping() {
    if (!matchMode_ || sel_ < 0 || sel_ >= int(rules().terrains.size()) || !host()) return setMessage(L"Select a terrain first");
    if (loading_) return setMessage(L"Tileset loading");
    int skipped = 0;
    const auto redo = redo_;
    if (!remember()) return;
    const int n = pasteText(host()->clipboardText(), skipped);
    if (n < 0) {  // (nothing changed: no undo step)
        undo_.pop_back(), redo_ = redo;
        return setMessage(skipped ? L"No tiles of this template in the text (group.subtile, tab, group.subtile)" : L"No mapping on the clipboard");
    }
    target_ = -1;
    changed();
    updateSuggestions();
    setMessage(L"Pasted " + std::to_wstring(n) + (n == 1 ? L" tile" : L" tiles") + (skipped ? L", " + std::to_wstring(skipped) + L" lines skipped" : L"") + L". Ctrl+Z: undo." + suggestionHint());
    invalidate();
}

// Each click: rect g's first variant, its left tile selected in Template tiles, then a click on that mod tile: first with
// Ctrl (that tile only: how many others it changed), undone, then with Ctrl+Shift (the fill). "all": the inside's rect.
// Mark as detailed for the first matched template pair that is not detailed, undone and done again (MOD-134).
std::string IsomRulesView::detailedTest() {
    async_ = false, setMatchModeTest(true), matchLayout();
    for (const MatchCell& m : std::vector<MatchCell>(matchCells_)) {
        matchSelectBlock(m.row, m.col, m.row, m.col);
        const std::vector<int> pieces = selectedPieces();
        if (pieces.empty() || isDetailed(pieces)) continue;
        markDetailed(pieces, true);
        const bool on = isDetailed(selectedPieces());
        undo(false);
        const bool off = !isDetailed(selectedPieces());
        undo(true);
        const bool redone = isDetailed(selectedPieces());
        markDetailed(selectedPieces(), false);
        const bool clean = terrain()->t.detailedMarks.empty();  // (back to what the tile group says: no mark)
        markDetailed(selectedPieces(), true), matchLayout();
        return std::string("detailed test: ") + (on && off && redone && clean ? "right" : "wrong");
    }
    return "detailed test: no variant";
}
std::string IsomRulesView::clicksTest(const std::string& clicks) {
    holdCanvas_ = true;
    setMatchModeTest(true), matchLayout();
    fillOnMatch_ = false;
    int plain = 0, n = 0, missed = 0, other = 0;
    double slowest = 0;
    auto mapped = [&] { return int(std::count_if(matchCells_.begin(), matchCells_.end(), [&](const MatchCell& m) { return matchMapped(m); })); };
    std::stringstream in(clicks);
    for (std::string one; std::getline(in, one, ',');) {
        int g = 0, group = 0, sub = 0;
        if (std::sscanf(one.c_str(), "%d:%d.%d", &g, &group, &sub) != 3) continue;
        if (g < 0) g = terrain() ? insideGroup(terrain()->t) : 0;
        bool done = false;
        for (const MatchCell& m : matchCells_) {
            if (done || std::none_of(m.targets.begin(), m.targets.end(), [&](const MatchTarget& x) { return x.g == g && x.k == 0 && x.h == 0; })) continue;
            const int row = m.row, col = m.col, before = mapped();
            const bool had = matchMapped(m);
            done = true, ++n;
            matchSelectBlock(row, col, row, col), matchStamp(palRowOf(group), sub, false), matchLayout();
            plain += mapped() - before != (had ? 0 : 1);
            undo(false), matchLayout();
            matchSelectBlock(row, col, row, col), fillOnMatch_ = n % 2 == 0;  // (every other click: by the menu's option)
            matchHoverRow_ = palRowOf(group), matchHoverCol_ = sub, matchCtrl_ = true, matchShift_ = !fillOnMatch_;  // (the preview of that click: what it does)
            const std::string was = mappingText(false);
            const auto from = std::chrono::steady_clock::now();
            updatePreview();
            slowest = std::max(slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
            const auto shown = previewTiles_;
            const bool kept = mappingText(false) == was;
            matchCtrl_ = matchShift_ = false, matchHoverRow_ = -1;
            std::map<uint16_t, uint16_t> old;
            for (const MatchCell& c : matchCells_) old[c.v] = matchTile(c.targets.front());
            const uint16_t clicked = m.v;
            matchStamp(palRowOf(group), sub, !fillOnMatch_), fillOnMatch_ = false, matchLayout();
            std::map<uint16_t, uint16_t> now;
            for (const MatchCell& c : matchCells_)
                if (const uint16_t v = matchTile(c.targets.front()); !isomrules::nullHalf(v) && (v != old[c.v] || c.v == clicked)) now[c.v] = v;
            other += !kept || now != shown;
            break;
        }
        missed += !done;
    }
    const int all = int(matchCells_.size()), now = mapped();
    std::printf("preview test: %d of %d previews differ from the click, the slowest %.0f ms\n", other, n, slowest);
    if (sel_ >= 0 && !matchCells_.empty()) {  // (a block of 16 x 4 with nothing matched: the most that a preview does)
        const auto kept = rules().terrains[size_t(sel_)];
        const std::string text = mappingText(false);
        std::string clear = text;
        int none = 0;
        for (size_t at = 0; (at = clear.find('\t', at)) != std::string::npos; ++at) clear.replace(at + 1, clear.find('\n', at) - at - 1, "-");
        pasteText(clear, none), matchLayout();
        matchSelectBlock(2, 0, 5, 15), matchHoverRow_ = palRowOf(3264), matchHoverCol_ = 0, matchCtrl_ = matchShift_ = true;
        const auto from = std::chrono::steady_clock::now();
        updatePreview();
        std::printf("preview test: a block of 16 x 4, %d tiles, %.0f ms\n", int(previewTiles_.size()), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
        matchCtrl_ = matchShift_ = false, matchHoverRow_ = -1, updatePreview();
        rules().terrains[size_t(sel_)] = kept, matchLayout();
    }
    const std::string text = mappingText(false);  // (copied, cleared, pasted: the same)
    int skipped = 0, none = 0;
    std::string clear = text;
    for (size_t at = 0; (at = clear.find('\t', at)) != std::string::npos; ++at) clear.replace(at + 1, clear.find('\n', at) - at - 1, "-");
    pasteText(clear, none), matchLayout();
    const int cleared = mapped(), back = pasteText("header\n99999.1\t5.5\n" + text, skipped);
    matchLayout();
    std::printf("paste test: %d tiles after the clear, %d pasted, %d skipped, %s\n", cleared, back, skipped, mappingText(false) == text ? "the same" : "NOT the same");
    {  // (Mirror from each matched tile, its mirror emptied: only the emptied tile changes; the preview the same; again: nothing)
        int bad = 0, done = 0;
        const auto kept = rules().terrains[size_t(sel_)];
        const auto mirrors = mirrorRects();
        for (size_t i = 0; i < matchCells_.size(); i += 7) {
            const MatchCell m = matchCells_[i];
            if (m.targets.empty() || !mirrors.count(m.targets.front().g)) continue;
            const MatchTarget x = m.targets.front(), to{mirrors.at(x.g), x.k, 1 - x.h};
            if (const int pi = matchPiece(to.g, to.k); pi >= 0 && matchTile(to) != matchTile(x)) matchPutHalf(to, uint16_t(to.h));
            else continue;
            matchSelectBlock(m.row, m.col, m.row, m.col);
            const std::string was = mappingText(false);
            mirrorHover_ = true, cmpMirror_.setFrame({0, 0, 1, 1}), updatePreview();
            const size_t shown = previewTiles_.size();
            const size_t steps = undo_.size();
            mirrorHover_ = false, updatePreview();
            matchMirror(mirrorSource());
            const std::string now = mappingText(false);
            int lines = 0;
            std::stringstream a(was), b(now);
            for (std::string p, q; std::getline(a, p) && std::getline(b, q);) lines += p != q;
            const bool filled = !isomrules::nullHalf(matchTile(to));
            matchMirror(mirrorSource());
            ++done, bad += lines != int(filled) || shown != size_t(filled) || mappingText(false) != now || undo_.size() != steps + size_t(filled);
            rules().terrains[size_t(sel_)] = kept, matchLayout();
        }
        std::printf("mirror test: %d tiles, %d wrong\n", done, bad);
    }
    {  // (a fill with another rect's tile, then the fill with the right one: as the right one alone; a rect's pair in one click)
        int bad = 0, pairs = 0, done = 0;
        const auto kept = rules().terrains[size_t(sel_)];
        const auto mirrors = mirrorRects();
        auto clear = [&](uint16_t g) {
            for (auto& p : rules().terrains[size_t(sel_)].t.pieces)
                if (p[0] == g) p[1] = 0, p[2] = 1;
            normalizeOf(rules().terrains[size_t(sel_)].t);
        };
        for (size_t i = 0; i < tmpl_.size(); i += 5) {
            const uint16_t g = tmpl_[i].group, o = tmpl_[(i + tmpl_.size() / 2) % tmpl_.size()].group;
            const uint16_t v = matchTile({g, 0, 0}), r = matchTile({g, 0, 1}), w = matchTile({o, 0, 0});
            const auto cell = std::find_if(matchCells_.begin(), matchCells_.end(), [&](const MatchCell& m) { return m.targets.size() == 1 && m.targets[0].g == g && m.targets[0].k == 0 && m.targets[0].h == 0; });
            if (cell == matchCells_.end() || isomrules::nullHalf(v) || isomrules::nullHalf(w) || v == w) continue;
            const int row = cell->row, col = cell->col;
            auto start = [&] {
                rules().terrains[size_t(sel_)] = kept, filled_.clear();
                clear(g);
                if (const auto m = mirrors.find(g); m != mirrors.end()) clear(m->second);
                matchLayout();
            };
            auto fill = [&](uint16_t x) { matchSelectBlock(row, col, row, col), matchStamp(palRowOf(x >> 4), x & 15, true), matchLayout(); };
            start(), fill(v);
            const std::string alone = mappingText(false);
            start(), fill(w), fill(v);
            ++done, bad += mappingText(false) != alone;
            undo(false), matchLayout(), fill(v), bad += mappingText(false) != alone;  // (the first fill back: still a fill's)
            if (r != v + 1 || (v & 1) || !wide_ || !rectRow(row)) continue;
            start(), matchSelectBlock(row, col, row + 1, col), matchStamp(palRowOf(v >> 4), v & 15), matchLayout();
            pairs += matchTile({g, 0, 0}) != v || matchTile({g, 0, 1}) != r;
        }
        rules().terrains[size_t(sel_)] = kept, filled_.clear(), holdCanvas_ = false, changed(), matchLayout();  // (its canvas)
        std::printf("refill test: %d rects, %d wrong, %d pairs wrong\n", done, bad, pairs);
    }
    badJoinsKey_ = "?", updateBadJoins();
    if (!badRects_.empty()) {
        std::printf("unjoined rects:");
        for (const auto& [g, edges] : badRects_) std::printf(" %d (%d)", int(g), int(edges));
        std::printf("\n");
    }
    return "clicks test: " + std::to_string(n) + " clicks, " + std::to_string(missed) + " missed, " + std::to_string(plain) + " plain clicks changed other tiles; " + std::to_string(now) + "/" + std::to_string(all) +
           " tiles matched, " + std::to_string(badJoins_.size()) + " unjoined edges";
}

// Each rect of a finished terrain: from its first variant's left tile alone, what the fill puts in, against the terrain's
// own tiles; then the canvas's edges that do not join.
std::string IsomRulesView::fillTest(bool pictures) {
    namespace tj = stardraft::tilejoin;
    async_ = false, setMatchModeTest(true), matchLayout(), updateSiblings();
    const auto* t = terrain();
    if (!t) return "fill test: no terrain";
    int right[8] = {}, all[8] = {};  // (4 on: with no other terrain's arrangement)
    // (0: the first variant's other half, 1: its variants, 2: the mirrored rect, 3: the inside)
    const int sg = insideGroup(t->t);
    std::vector<uint16_t> rects;
    for (const auto& r : tmpl_) rects.push_back(r.group);
    if (sg >= 0) rects.push_back(uint16_t(sg));
    std::string bad;
    for (uint16_t g : rects) {
        const MatchTarget x{g, 0, 0};
        const uint16_t v = matchTile(x);
        if (isomrules::nullHalf(v)) continue;
        int wrong = 0;
        for (int alone = 0; alone < 2; ++alone)
        for (const auto& [at, w] : fillOf(x, v, {}, !alone)) {
            const uint16_t is = matchTile(at);
            if (isomrules::nullHalf(is) || (at.g == g && at.k == 0 && at.h == 0)) continue;
            const int what = (g == sg ? 3 : at.g != g ? 2 : at.k ? 1 : 0) + 4 * alone;
            ++all[what], right[what] += is == w, wrong += !alone && is != w;
        }
        if (wrong) bad += " " + std::to_string(g);
    }
    std::string out = "fill test:";
    const char* const names[8] = {"half", "variants", "mirror", "inside", "alone half", "alone variants", "alone mirror", "alone inside"};
    for (int i = 0; i < 8; ++i) out += std::string(i ? ", " : " ") + names[i] + " " + std::to_string(right[i]) + "/" + std::to_string(all[i]);
    badJoinsKey_ = "?", updateBadJoins();
    out += "; unjoined edges " + std::to_string(badJoins_.size()) + " of " + std::to_string(places_.size()) + " rects";
    if (pictures) out += "; wrong:" + bad;
    if (places_.empty() || sel_ < 0) return out;
    // (F8: each rect in turn with another rect's tiles: is it the first one F8 goes to, or among them; the finished
    // terrain itself: how many)
    int first = 0, among = 0, tried = 0;
    const size_t clean = badRects_.size();
    auto& pieces = rules().terrains[size_t(sel_)].t.pieces;
    const auto kept = pieces;
    for (size_t i = 0; joinsKnown_ && i < tmpl_.size(); i += 5) {
        const uint16_t a = tmpl_[i].group, b = tmpl_[(i + tmpl_.size() / 2) % tmpl_.size()].group;
        const auto from = std::find_if(kept.begin(), kept.end(), [&](const auto& p) { return p[0] == b && !isomrules::anyNull(p); });
        if (from == kept.end() || std::none_of(places_.begin(), places_.end(), [&](const Place& p) { return p.piece >= 0 && p.piece < int(kept.size()) && kept[size_t(p.piece)][0] == a; })) continue;
        for (auto& p : pieces)
            if (p[0] == a) p[1] = (*from)[1], p[2] = (*from)[2];
        badJoinsKey_ = "?", updateBadJoins();
        ++tried, first += !badRects_.empty() && badRects_[0].first == a;
        among += std::any_of(badRects_.begin(), badRects_.end(), [&](const auto& r) { return r.first == a; });
        pieces = kept;
    }
    pieces = kept, badJoinsKey_ = "?";
    // (Mirror: each rect's tiles into its emptied mirror, against the terrain's own; and one step's time)
    int mirrored = 0, mirrors = 0;
    double slow = 0;
    for (const auto& [g, o] : mirrorRects()) {
        if (g == o) continue;
        std::map<std::array<int, 2>, uint16_t> is;
        MatchPuts from;
        for (int k = 0, n = vanillaVariants(g); k < n; ++k)
            for (int h = 0; h < 2; ++h) {
                if (const uint16_t v = matchTile({g, k, h}); !isomrules::nullHalf(v)) from.push_back({{g, k, h}, v});
                if (const uint16_t v = matchTile({o, k, h}); !isomrules::nullHalf(v)) is[{k, h}] = v;
            }
        for (auto& p : pieces)
            if (p[0] == o) p[1] = 0, p[2] = 1;
        const auto at = std::chrono::steady_clock::now();
        for (const auto& [x, w] : openFill(from, true))
            if (const auto it = is.find({x.k, x.h}); it != is.end()) ++mirrors, mirrored += it->second == w;
        slow = std::max(slow, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - at).count());
        pieces = kept;
    }
    out += "; mirror command " + std::to_string(mirrored) + "/" + std::to_string(mirrors) + ", slowest " + std::to_string(int(slow)) + " ms";
    out += "; F8 first " + std::to_string(first) + "/" + std::to_string(tried) + ", F8 any " + std::to_string(among) + "/" + std::to_string(tried) + ", F8 clean " + std::to_string(clean) + "/" + std::to_string(tmpl_.size());
    // (Walkability: the matched tiles with a part that differs)
    int differ = 0, much = 0, tiles = 0;
    for (const MatchCell& m : matchCells_)
        if (const uint16_t v = m.targets.empty() ? uint16_t(0) : matchTile(m.targets.front()); !isomrules::nullHalf(v)) {
            int k = 0;
            for (int i = 0; i < 16; ++i) k += walkDiffers(m.v, v, i);
            ++tiles, differ += k > 0, much += k >= 4;
        }
    out += "; height wrong " + std::to_string(offHeight_.size()) + "/" + std::to_string(tmpl_.size());
    out += suggestTest();
    out += ", walk any " + std::to_string(differ) + "/" + std::to_string(tiles) + ", walk 4 " + std::to_string(much) + "/" + std::to_string(tiles);
    return out;
}

// A finished terrain with all but its first rect's first variant taken back: what is suggested, against its own tiles.
// ("alone": with no other terrain of the border)
std::string IsomRulesView::suggestTest() {
    std::string out;
    if (matchCells_.empty() || tmpl_.empty()) return out;
    const auto kept = rules().terrains[size_t(sel_)];
    std::map<uint16_t, uint16_t> is;
    for (const MatchCell& m : matchCells_)
        if (!m.targets.empty() && !insideTiles_.count(m.v)) is[m.v] = matchTile(m.targets.front());
    const uint16_t first = tmpl_.front().group;
    for (auto& p : rules().terrains[size_t(sel_)].t.pieces)
        if (p[0] != first || p[1] != matchTile({first, 0, 0})) p[1] = 0, p[2] = 1;
    normalizeOf(rules().terrains[size_t(sel_)].t);
    for (int alone = 0; alone < 2; ++alone) {
        const auto all = siblings_;
        if (alone) siblings_.clear();
        suggKey_ = "?", updateSuggestions();
        int n[4] = {}, right[4] = {};  // (all, clear, the match of Accept all, both)
        for (const auto& [t, s] : sugg_) {
            const auto it = is.find(t);
            if (it == is.end() || isomrules::nullHalf(it->second)) continue;
            const bool clear = s.confidence >= kSure, alike = pct(t, s.mod) >= allMatch();
            const bool in[4] = {true, clear, alike, clear && alike};
            for (int i = 0; i < 4; ++i) n[i] += in[i], right[i] += in[i] && s.mod == it->second;
        }
        const char* const names[4] = {"suggested", "clear", "near", "clear near"};
        for (int i = 0; i < 4; ++i) out += std::string(", ") + (alone ? "alone " : "") + names[i] + " " + std::to_string(right[i]) + "/" + std::to_string(n[i]);
        siblings_ = all;
    }
    rules().terrains[size_t(sel_)] = kept, suggKey_ = "?";
    return out;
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
    updateSuggestions(), updatePreview();
    const std::set<std::pair<uint16_t, uint16_t>> rare = ovMine_ ? tileset_.detailedPieces(t->t) : std::set<std::pair<uint16_t, uint16_t>>{};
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
        if (ovWalk_ && !m.targets.empty())
            if (const uint16_t v = matchTile(m.targets.front()); !isomrules::nullHalf(v)) paintWalkDiffers(c, m.v, v, r);
        if (const auto it = previewTiles_.find(m.v); it != previewTiles_.end()) {  // (Ctrl over a mod tile: what a click puts in)
            drawTile(c, it->second, r), c.frame(r, kAccent, scale(1));
            continue;
        }
        bool matched = !m.targets.empty();
        for (const MatchTarget& x : m.targets) matched = matched && !isomrules::nullHalf(matchTile(x));
        if (matched) {
            const int px = markPixel(r.width());
            if (ovMine_) pixelMark(c, r.right - 7 * px, r.top, px, Mark::Check, kMarkGreen);  // (mapped: a check, top right)
            const auto& pieces = t->t.pieces;  // (a detailed variant: a D, bottom left)
            const auto isRare = [&](const MatchTarget& x) { const int pi = matchPiece(x.g, x.k); return pi >= 0 && rare.count({pieces[size_t(pi)][1], pieces[size_t(pi)][2]}) > 0; };
            if (ovMine_ && !rare.empty() && std::any_of(m.targets.begin(), m.targets.end(), isRare)) pixelMark(c, r.left, r.bottom - 7 * px, px, Mark::Detailed, kMarkBlue);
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
