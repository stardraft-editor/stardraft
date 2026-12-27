// The New map page's rows and its preview (views_new_page.inc has the class): the named steps, the check boxes, the number
// rows, the terrain layers, Remix's map cards, the widgets on the preview, the preview's picture and its zoom buttons.

template <size_t N>
int NewPageView::stepsRow(draw::Canvas& c, int x, int y, int labelW, int right, const wchar_t* label, const genpage::Step (&steps)[N], int value,
                          std::function<void(int)> set, const wchar_t* tip) {
    const int rowH = scale(stardraft::kit::kFormRowH), bh = scale(stardraft::kit::kButtonH), by = y + (rowH - bh) / 2;
    c.text({x, y, x + labelW - scale(8), y + rowH}, label, kDim, draw::kMiddle | draw::kEllipsis);
    Hit name;
    name.r = {x, y, x + labelW, y + rowH}, name.name = label, name.tip = tip;
    hits_.push_back(name);
    const int x0 = x + labelW, w = right - x0;
    for (size_t k = 0; k < N; ++k) {  // (joined segments: each touches the next)
        const int sx = x0 + int(w * k / N) - (k ? 1 : 0), ex = x0 + int(w * (k + 1) / N);
        const draw::Rect r{sx, by, ex, by + bh};
        const bool on = steps[k].value == value;
        kitpaint::drawButtonFace(c, r, steps[k].label, on ? kitpaint::Tone::Primary : kitpaint::Tone::Normal,
                                 hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        if (on) c.roundBox(r, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)), std::max(1, scale(2)));
        const int v = steps[k].value;
        hitAdd(r, [set, v] { set(v); }, steps[k].tip);
        hits_.back().name = std::wstring(label) + L": " + steps[k].label;
    }
    return y + rowH;
}

int NewPageView::checkRow(draw::Canvas& c, int x, int y, int labelW, int right, const wchar_t* label, bool on, std::function<void(bool)> set,
                          const wchar_t* tip) {
    const int rowH = scale(stardraft::kit::kFormRowH), s = scale(16);
    const draw::Rect r{x, y, std::min(right, x + labelW + s + scale(8)), y + rowH};
    const std::wstring text = tr(label);
    if (c.measure(text) > labelW - scale(8)) {  // (a long label: the box at the left, the label at its right)
        const draw::Rect wide{x, y, std::min(right, x + s + scale(8) + c.measure(text)), y + rowH};
        const bool over = hot(wide);
        kitpaint::drawCheckMark(c, {x, y + (rowH - s) / 2, x + s, y + (rowH - s) / 2 + s}, on, over, true);
        c.text({x + s + scale(8), y, right, y + rowH}, text, over ? kText : kDim, draw::kMiddle | draw::kEllipsis);
        hitAdd(wide, [set, on] { set(!on); }, tip);
        hits_.back().name = label;
        return y + rowH;
    }
    const bool over = hot(r);
    c.text({x, y, x + labelW - scale(8), y + rowH}, label, over ? kText : kDim, draw::kMiddle | draw::kEllipsis);
    kitpaint::drawCheckMark(c, {x + labelW, y + (rowH - s) / 2, x + labelW + s, y + (rowH - s) / 2 + s}, on, over, true);
    hitAdd(r, [set, on] { set(!on); }, tip);
    hits_.back().name = label;
    return y + rowH;
}

// The terrain layers (TER-114). A row each: the terrain (a dropdown with its color), its amount (a slider and the
// number), its size (five dots, tiny to huge), its edges (smooth to rough), then Randomize, Show or hide and Remove (the
// eye always; the others when the pointer is on the row). After a preview, the row of a terrain's last layer shows the
// share that the terrain got, with a warning when it got less than half of its layers' amount. With features or an
// image, the sea's and the high ground's layers are dim with a lock: the features or the image put them. Then Add layer.
int NewPageView::mapCards(draw::Canvas& c, int x, int y, int right) {
    const std::vector<std::filesystem::path> maps = settings.learnFrom;
    const int cardW = scale(168), pad = scale(6), imgH = scale(118), lineH = scale(20), gap = scale(10);
    const int cardH = pad + imgH + scale(4) + 2 * lineH + pad;
    const draw::Rect strip{x, y, right, y + cardH};
    mapsStrip_ = strip;
    const int contentW = int(maps.size()) * (cardW + gap) - gap;
    mapsMax_ = std::max(0, contentW - strip.width());
    mapsScroll_ = std::clamp(mapsScroll_, 0, mapsMax_);
    c.pushClip(strip);
    for (size_t i = 0; i < maps.size(); ++i) {
        const int left = x + int(i) * (cardW + gap) - mapsScroll_;
        const draw::Rect r{left, y, left + cardW, y + cardH};
        if (r.right <= strip.left || r.left >= strip.right) continue;
        const draw::Rect seen{std::max(r.left, strip.left), r.top, std::min(r.right, strip.right), r.bottom};
        const bool over = hot(seen), first = i == 0;
        const bool otherTileset = !first && sampleMapEra(maps[i]) != sampleMapEra(maps[0]);  // (a reference map of another tileset)
        const bool unused = !first && (otherTileset || settings.remixIsom);  // (Isometric uses no reference maps)
        kitpaint::drawBox(c, r, over ? kCtlHot : kCtl, first ? kAccent : over ? kBorderHot : kBorder);
        const draw::Rect pic{r.left + pad, r.top + pad, r.right - pad, r.top + pad + imgH};
        c.fill(pic, kBg);
        if (draw::Bitmap* image = host_.mapPicture(maps[i]); image && image->width() > 0 && image->height() > 0) {
            const double fit = std::min(double(pic.width()) / image->width(), double(pic.height()) / image->height());
            const int iw = std::max(1, int(image->width() * fit)), ih = std::max(1, int(image->height() * fit));
            const int ix = pic.left + (pic.width() - iw) / 2, iy = pic.top + (pic.height() - ih) / 2;
            c.bitmap(*image, {0, 0, image->width(), image->height()}, {ix, iy, ix + iw, iy + ih}, true);
        } else {
            const int side = scale(28), mx = (pic.left + pic.right) / 2, my = (pic.top + pic.bottom) / 2;
            c.icon({mx - side / 2, my - side / 2, mx + side / 2, my + side / 2}, int(UiIcon::Map), kFaint, side);
        }
        const int ty = pic.bottom + scale(4);
        c.text({r.left + pad + scale(2), ty, r.right - pad, ty + lineH}, maps[i].stem().wstring(), unused ? kDim : kText, draw::kMiddle | draw::kEllipsis);
        c.text({r.left + pad + scale(2), ty + lineH, r.right - pad, ty + 2 * lineH}, otherTileset ? tr(L"Not used: other tileset") : unused ? tr(L"Not used with Isometric") : host_.mapDetails(maps[i]),
               kDim, draw::kMiddle | draw::kEllipsis);
        hitAdd(seen, nullptr, maps[i].wstring(), draw::Cursor::Arrow);
        if (over) {  // (remove: on hover, at the picture's top right)
            const int is = scale(stardraft::kit::kIconBox);
            const draw::Rect rm{pic.right - is - scale(2), pic.top + scale(2), pic.right - scale(2), pic.top + is + scale(2)};
            if (rm.left >= strip.left && rm.right <= strip.right) {
                c.roundBox(rm, hot(rm) ? kCtlHot : kCtl, kBorder, float(scale(4)));
                c.icon(rm, int(UiIcon::Close), hot(rm) ? kBad : kDim, scale(16));
                hitAdd(rm, [this, f = maps[i]] {
                    auto& v = settings.learnFrom;
                    const bool front = !v.empty() && v.front() == f;
                    v.erase(std::remove(v.begin(), v.end(), f), v.end());
                    if (front && !v.empty())  // (the next map is the one remixed: its tileset)
                        if (const int era = sampleMapEra(v.front()); era >= 0) settings.era = uint16_t(era), loadTileset();
                    changed();
                }, L"Remove this map");
            }
        }
    }
    c.popClip();
    int bottom = strip.bottom;
    if (mapsMax_ > 0) {  // (the bar: drag it, or click the track)
        const int barH = scale(6), track = strip.width();
        const draw::Rect tk{strip.left, bottom + scale(4), strip.right, bottom + scale(4) + barH};
        const int thumbW = std::max(scale(32), track * strip.width() / std::max(1, contentW));
        const int thumbX = tk.left + (track - thumbW) * mapsScroll_ / mapsMax_;
        const draw::Rect th{thumbX, tk.top, thumbX + thumbW, tk.bottom};
        c.roundBox(tk, kBg, draw::kNone, float(barH / 2));
        c.roundBox(th, hot(tk) || dragKey_ == "maps" ? kBorderHot : kBorder, draw::kNone, float(barH / 2));
        const draw::Rect grab{tk.left, tk.top - scale(4), tk.right, tk.bottom + scale(4)};
        hitAdd(grab, nullptr, L"", draw::Cursor::Arrow);
        hits_.back().key = "maps";
        hits_.back().press = [this, left = tk.left, track, thumbW](draw::Point p) {
            const int room = std::max(1, track - thumbW);
            mapsScroll_ = std::clamp((p.x - left - thumbW / 2) * mapsMax_ / room, 0, mapsMax_);
        };
        bottom = tk.bottom;
    }
    return bottom;
}

int NewPageView::imageCard(draw::Canvas& c, int x, int y, int right) {
    const std::filesystem::path& file = settings.image;
    if (imageBmpFor_ != file) {  // (the picture: the image at 256 pixels at most)
        imageBmpFor_ = file, imageW_ = imageH_ = 0;
        imageBmp_.resize(0, 0);
        std::vector<uint8_t> rgba;
        if (readImageFile(file, imageW_, imageH_, rgba) && imageW_ > 0 && imageH_ > 0) {
            const int k = std::max(1, (std::max(imageW_, imageH_) + 255) / 256), bw = std::max(1, imageW_ / k), bh = std::max(1, imageH_ / k);
            imageBmp_.resize(bw, bh);
            imageBmp_.opaque = true;
            uint32_t* d = imageBmp_.pixels();
            for (int py = 0; py < bh; ++py)
                for (int px = 0; px < bw; ++px) {
                    const uint8_t* q = &rgba[(size_t(py * k) * size_t(imageW_) + size_t(px * k)) * 4];
                    const uint32_t a = q[3], bg = ((px / 6 + py / 6) & 1) ? 58 : 44;  // (transparent parts: a checker)
                    const uint32_t r = (q[0] * a + bg * (255 - a)) / 255, g = (q[1] * a + bg * (255 - a)) / 255, b = (q[2] * a + bg * (255 - a)) / 255;
                    d[size_t(py) * size_t(bw) + size_t(px)] = 0xFF000000u | b << 16 | g << 8 | r;
                }
            imageBmp_.changed();
        }
    }
    const int cardW = scale(168), pad = scale(6), imgH = scale(118), lineH = scale(20);
    const draw::Rect r{x, y, std::min(right, x + cardW), y + pad + imgH + scale(4) + 2 * lineH + pad};
    const bool over = hot(r);
    kitpaint::drawBox(c, r, over ? kCtlHot : kCtl, kAccent);
    const draw::Rect pic{r.left + pad, r.top + pad, r.right - pad, r.top + pad + imgH};
    c.fill(pic, kBg);
    if (imageBmp_.width() > 0 && imageBmp_.height() > 0) {
        const double fit = std::min(double(pic.width()) / imageBmp_.width(), double(pic.height()) / imageBmp_.height());
        const int iw = std::max(1, int(imageBmp_.width() * fit)), ih = std::max(1, int(imageBmp_.height() * fit));
        const int ix = pic.left + (pic.width() - iw) / 2, iy = pic.top + (pic.height() - ih) / 2;
        c.bitmap(imageBmp_, {0, 0, imageBmp_.width(), imageBmp_.height()}, {ix, iy, ix + iw, iy + ih}, true);
    } else {
        const int side = scale(28), mx = (pic.left + pic.right) / 2, my = (pic.top + pic.bottom) / 2;
        c.icon({mx - side / 2, my - side / 2, mx + side / 2, my + side / 2}, int(UiIcon::DatImages), kFaint, side);
    }
    const int ty = pic.bottom + scale(4);
    c.text({r.left + pad + scale(2), ty, r.right - pad, ty + lineH}, file.stem().wstring(), kText, draw::kMiddle | draw::kEllipsis);
    c.text({r.left + pad + scale(2), ty + lineH, r.right - pad, ty + 2 * lineH},
           imageW_ > 0 ? std::to_wstring(imageW_) + L" x " + std::to_wstring(imageH_) : std::wstring(tr(L"Cannot be read")), imageW_ > 0 ? kDim : kWarn,
           draw::kMiddle | draw::kEllipsis);
    hitAdd(r, nullptr, file.wstring(), draw::Cursor::Arrow);
    return r.bottom;
}

int NewPageView::layerRows(draw::Canvas& c, int x, int y, int labelW, int right) {
    MeleeSettings& s = settings;
    const int rowH = scale(stardraft::kit::kFormRowH), fieldH = scale(stardraft::kit::kFieldH), is = scale(16);
    y = sectionRow(c, x, right, y, L"Terrain fields");
    y = layerShares(c, x, y, right);
    const bool levelsSet = s.kind <= 2 || s.kind == 5;
    const GenTerrain* byId[1024] = {};
    std::vector<stardraft::kit::DropdownItem> items;
    std::vector<uint16_t> ids;
    for (const GenTerrain& g : roles) {
        if (g.id < 1024) byId[g.id] = &g;
        if (g.role == GenTerrain::Base || (s.kind <= 2 && (g.role == GenTerrain::Sea || g.role == GenTerrain::High))) continue;
        stardraft::kit::DropdownItem it;
        it.label = std::wstring(size_t(std::max(0, g.depth - 1)) * 2, L' ') + tr(widen(g.name));
        it.image = terrainImage(g.id);
        items.push_back(std::move(it)), ids.push_back(g.id);
    }
    auto info = [&byId](uint16_t t) -> const GenTerrain* { return t < 1024 ? byId[t] : nullptr; };
    // The amount each terrain asked for (its layers that are on), and its last layer (the row that shows what it got).
    std::map<uint16_t, int> asked;
    std::map<uint16_t, size_t> last;
    for (size_t i = 0; i < s.layers.size(); ++i) {
        if (s.layers[i].on) asked[s.layers[i].terrain] += s.layers[i].amount;
        last[s.layers[i].terrain] = i;
    }
    for (size_t i = 0; i < s.layers.size(); ++i) {
        const MeleeSettings::Layer L = s.layers[i];
        const GenTerrain* g = info(L.terrain);
        const bool locked = levelsSet && g && (g->role == GenTerrain::Sea || g->role == GenTerrain::High);
        if (locked && s.kind <= 2) continue;  // (the features' sliders set them: no row)
        const draw::Rect row{x, y, right, y + rowH};
        const bool over = hot(row), active = L.on && !locked;
        const int cy = y + rowH / 2;
        // Right to left: Remove, Randomize, Show; the share that the terrain got; edges; size; amount.
        const int iconW = scale(24);
        const draw::Rect rm{right - iconW, y, right, y + rowH}, dice{rm.left - iconW, y, rm.left, y + rowH}, eye{dice.left - iconW, y, dice.left, y + rowH};
        auto iconAt = [&](draw::Rect r, UiIcon icon, COLORREF ink) {
            c.icon({(r.left + r.right - is) / 2, cy - is / 2, (r.left + r.right + is) / 2, cy + is / 2}, int(icon), hot(r) ? kAccent : ink, is);
        };
        iconAt(eye, L.on ? UiIcon::Show : UiIcon::ShowOff, L.on ? kDim : kFaint);
        hitAdd(eye, [this, i] {
            if (i < settings.layers.size()) settings.layers[i].on = !settings.layers[i].on, changed();
        }, L.on ? L"Hide this field" : L"Show this field");
        hits_.back().name = L"Field: show or hide";
        if (over && !locked) {
            iconAt(dice, UiIcon::Shuffle, kDim);
            hitAdd(dice, [this, i] {
                if (i >= settings.layers.size()) return;
                rng_ = rng_ * 6364136223846793005ull + 1442695040888963407ull + uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
                const std::vector<MeleeSettings::Layer> r = randomLayers(settings.era, tileset, uint32_t(rng_ >> 33));
                if (r.empty()) return;
                MeleeSettings::Layer& L2 = settings.layers[i];  // (its terrain stays: a new amount, size and edges)
                L2.amount = r[0].amount, L2.size = r[0].size, L2.edges = r[0].edges, L2.on = true;
                setSeed(seed, pins);
            }, L"Random amount, size and edges for this field");
            hits_.back().name = L"Field: randomize";
        }
        if (over) {
            iconAt(rm, UiIcon::Delete, kDim);
            hitAdd(rm, [this, i] {
                if (i >= settings.layers.size()) return;
                if (settings.layers.size() == 1) settings.layers[0].on = false;  // (the last one: hidden, the ground alone)
                else settings.layers.erase(settings.layers.begin() + long(i));
                changed();
            }, L"Remove this field");
            hits_.back().name = L"Field: remove";
        }
        const int gotW = scale(52), gx1 = eye.left - scale(4), gx0 = gx1 - gotW;
        if (resultFor && !locked && last[L.terrain] == i && L.terrain < result.layerGot.size()) {
            const int got = int(std::lround(result.layerGot[L.terrain] * 100)), want = asked[L.terrain];
            const bool short_ = want >= 4 && got * 2 < want;
            c.text({gx0, y, gx1, y + rowH}, std::to_wstring(got) + L"%", short_ ? kWarn : kFaint, draw::kMiddle | draw::kRight);
            if (short_) {
                const draw::Rect wr{gx0, cy - is / 2, gx0 + is, cy + is / 2};
                c.icon(wr, int(UiIcon::Warning), kWarn, is);
                const GenTerrain* par = g ? info(g->parent ? g->parent : roles.empty() ? 0 : roles.front().id) : nullptr;
                if (g && g->blocky && s.kind <= 2)
                    hitAdd({gx0, y, gx1, y + rowH}, nullptr, tr(L"Less than asked: paths and bases cannot have this terrain"), draw::Cursor::Arrow);
                else
                    hitAdd({gx0, y, gx1, y + rowH}, nullptr,
                           std::wstring(tr(L"Less than asked: there is little room on ")) + (par ? std::wstring(tr(widen(par->name))) : std::wstring()) +
                               tr(L". Add a field of it, or a smaller amount."),
                           draw::Cursor::Arrow);
            } else
                hitAdd({gx0, y, gx1, y + rowH}, nullptr, tr(L"The share of the map that this terrain got"), draw::Cursor::Arrow);
        }
        // The terrain: a dropdown (locked: its name, dim, and a lock).
        const int nameW = std::min(labelW, scale(170));
        const draw::Rect nr{x, y + (rowH - fieldH) / 2, x + nameW - scale(8), y + (rowH - fieldH) / 2 + fieldH};
        std::unique_ptr<NewPageDropdown>& dd = layerDrops_[i];
        if (!dd) {
            dd = std::make_unique<NewPageDropdown>();
            add(*dd, {0, 0, 0, 0});
            dd->setVisible(false);
        }
        const uint16_t itemsKey = uint16_t((s.era + 1) * 2 + (s.kind <= 2));  // (the items of this tileset, with features or not)
        if (layerDropEra_[i] != itemsKey) {
            dd->setItems(items);
            layerDropEra_[i] = itemsKey;
        }
        dd->onChange = [this, i, ids](int k) {
            if (i < settings.layers.size() && k >= 0 && size_t(k) < ids.size()) settings.layers[i].terrain = ids[size_t(k)], changed();
        };
        if (locked) {
            c.fill({nr.left, cy - scale(5), nr.left + scale(10), cy + scale(5)}, terrainColor(L.terrain));
            c.text({nr.left + scale(16), y, nr.right, y + rowH}, g ? std::wstring(tr(widen(g->name))) : std::wstring(), kFaint, draw::kMiddle | draw::kEllipsis);
            const draw::Rect lr{nr.right + scale(8), cy - is / 2, nr.right + scale(8) + is, cy + is / 2};
            c.icon(lr, int(UiIcon::Lock), kFaint, is);
            hitAdd({nr.left, y, gx0, y + rowH}, nullptr, s.kind == 5 ? tr(L"The image puts this terrain") : tr(L"The features put this terrain"), draw::Cursor::Arrow);
            y += rowH;
            continue;
        }
        const auto at = std::find(ids.begin(), ids.end(), L.terrain);
        const int k = at == ids.end() ? -1 : int(at - ids.begin());
        if (k >= 0 && dd->value() != k) dd->setValue(k);
        if (rowShows(nr)) dd->setFrame(nr), placedDrops_.insert(i);
        // Amount, size (dots) and edges, from the name to the share it got.
        const int ex1 = gx0 - scale(8), ex0 = ex1 - scale(56);
        const int dotW = scale(15), sx1 = ex0 - scale(12), sx0 = sx1 - 5 * dotW;
        const int nx1 = sx0 - scale(10), nx0 = nx1 - scale(40), ax0 = nr.right + scale(16), ax1 = nx0 - scale(8);
        const COLORREF ink = active ? kText : kFaint;
        if (ax1 > ax0) {
            const draw::Rect area{ax0 - scale(6), y, ax1 + scale(6), y + rowH};
            kitpaint::drawSliderFace(c, ax0, ax1, cy, float(std::clamp(L.amount, 0, 60)) / 60.0f, hot(area));
            Hit h;
            h.r = area, h.cursor = draw::Cursor::Hand, h.name = L"Field: amount", h.tip = tr(L"The share of the map"), h.key = "amount " + std::to_string(i);
            h.press = [this, i, ax0, ax1](draw::Point pt) {
                const int v = int(std::lround(std::clamp(float(pt.x - ax0) / float(std::max(1, ax1 - ax0)), 0.0f, 1.0f) * 60));
                if (i < settings.layers.size() && settings.layers[i].amount != v) settings.layers[i].amount = v, settings.layers[i].on = true, changed();
            };
            h.wheel = [this, i](int dir) {
                if (i < settings.layers.size()) settings.layers[i].amount = std::clamp(settings.layers[i].amount + dir, 0, 60), changed();
            };
            hits_.push_back(h);
        }
        c.text({nx0, y, nx1, y + rowH}, std::to_wstring(L.amount) + L"%", ink, draw::kMiddle | draw::kRight);
        for (int d = 0; d < 5; ++d) {  // (the size: dots of growing size; the layer's is filled)
            const draw::Rect dr{sx0 + d * dotW, y, sx0 + (d + 1) * dotW, y + rowH};
            const int rad = scale(2) + d * std::max(1, scale(1)) + (d >= 3 ? std::max(1, scale(1)) : 0);
            const draw::Rect dot{(dr.left + dr.right) / 2 - rad, cy - rad, (dr.left + dr.right) / 2 + rad, cy + rad};
            const bool sel = L.size == d;
            c.roundBox(dot, sel ? (active ? kAccent : kFaint) : draw::kNone, sel ? draw::kNone : (hot(dr) ? kAccent : kFaint), float(rad), sel ? 0 : std::max(1, scale(1)));
            hitAdd(dr, [this, i, d] {
                if (i < settings.layers.size()) settings.layers[i].size = d, settings.layers[i].on = true, changed();
            }, genpage::kLayerSizeTips[d]);
            hits_.back().name = L"Field: size";
        }
        {
            const draw::Rect area{ex0 - scale(4), y, ex1 + scale(4), y + rowH};
            kitpaint::drawSliderFace(c, ex0, ex1, cy, float(std::clamp(L.edges, 0, 100)) / 100.0f, hot(area));
            Hit h;
            h.r = area, h.cursor = draw::Cursor::Hand, h.name = L"Field: edges", h.tip = tr(L"Edges: smooth to rough"), h.key = "edges " + std::to_string(i);
            h.press = [this, i, ex0, ex1](draw::Point pt) {
                const int v = int(std::lround(std::clamp(float(pt.x - ex0) / float(std::max(1, ex1 - ex0)), 0.0f, 1.0f) * 100));
                if (i < settings.layers.size() && settings.layers[i].edges != v) settings.layers[i].edges = v, changed();
            };
            h.wheel = [this, i](int dir) {
                if (i < settings.layers.size()) settings.layers[i].edges = std::clamp(settings.layers[i].edges + 5 * dir, 0, 100), changed();
            };
            hits_.push_back(h);
        }
        y += rowH;
    }
    // Add layer: the next terrain that has no layer (else the first), medium size.
    const std::wstring al = tr(L"Add field");
    const int bh = scale(stardraft::kit::kButtonH);
    const draw::Rect ar{x, y + (rowH - bh) / 2, x + scale(34) + c.measure(al), y + (rowH - bh) / 2 + bh};
    kitpaint::drawButtonFace(c, ar, L"", kitpaint::Tone::Normal, hot(ar) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
    c.icon({ar.left + scale(8), ar.top + (bh - is) / 2, ar.left + scale(8) + is, ar.top + (bh + is) / 2}, int(UiIcon::Add), kText, is);
    c.text({ar.left + scale(28), ar.top, ar.right - scale(6), ar.bottom}, al, kText, draw::kMiddle);
    hitAdd(ar, [this, ids] {
        uint16_t t = ids.empty() ? 0 : ids.front();
        for (uint16_t id : ids) {
            bool used = false;
            for (const MeleeSettings::Layer& L : settings.layers) used |= L.terrain == id;
            if (!used) {
                t = id;
                break;
            }
        }
        if (!t) return;
        settings.layers.push_back({t, 10, 2, 35, true});
        changed();
    }, L"A new field: a terrain in shapes of one size");
    hits_.back().name = L"Add field";
    return y + rowH;
}

int NewPageView::numberRow(draw::Canvas& c, int x, int y, int labelW, int right, const char* id, const wchar_t* label, int value, int lo, int hi,
                           int step, std::function<int(int)> shown, std::function<void(int)> set, const wchar_t* unit, const wchar_t* tip,
                           std::span<const uint16_t> stops) {
    const int rowH = scale(stardraft::kit::kFormRowH), fieldH = scale(stardraft::kit::kFieldH), cy = y + rowH / 2;
    auto show = [shown](int v) { return shown ? shown(v) : v; };
    const size_t rowFirst = hits_.size();  // (the row's first hit: the one for the whole row goes before it)
    const auto old = rows_.find(id);
    const bool moved = old != rows_.end() && old->second.value != value;  // (the arrows, the slider or the wheel set it)
    rows_[id] = {lo, hi, step, value, shown, set, label};
    c.text({x, y, x + labelW - scale(8), y + rowH}, label, kDim, draw::kMiddle | draw::kEllipsis);
    Hit name;
    name.r = {x, y, x + labelW, y + rowH}, name.name = label, name.tip = tip;
    hits_.push_back(name);
    // The number box and its arrows.
    std::unique_ptr<stardraft::kit::TextField>& box = boxes_[id];
    if (!box) {
        box = std::make_unique<stardraft::kit::TextField>();
        add(*box, {0, 0, 0, 0});
        box->setVisible(false), box->setTabStop(true), box->setMaxLength(6);
        const std::string key = id;
        box->onEnter = box->onFocusLost = [this, key] { commitBox(key); };
    }
    const int bx0 = x + labelW, bw = scale(52), aw = scale(16), fy = y + (rowH - fieldH) / 2;
    const draw::Rect fr{bx0, fy, bx0 + bw, fy + fieldH};
    const std::wstring text = std::to_wstring(show(value));
    if ((!box->hasFocus() || moved) && box->text() != text) box->setText(text);
    if (rowShows(fr)) box->setFrame(fr), placed_.insert(id);
    const draw::Rect ar{fr.right + scale(2), fy, fr.right + scale(2) + aw, fy + fieldH};
    draw::Rect up{ar.left, ar.top, ar.right, (ar.top + ar.bottom) / 2}, down{ar.left, up.bottom, ar.right, ar.bottom};
    const bool overArrows = hot(ar);
    kitpaint::drawGlyph(c, up, UiIcon::ChevronUp, overArrows && hot(up) ? kText : kDim, 7);
    kitpaint::drawGlyph(c, down, UiIcon::ChevronDown, overArrows && hot(down) ? kText : kDim, 7);
    const int v0 = value;
    // (`stops`: the arrows and the wheel go to the next stop, the slider to the nearest; a typed number can be between them)
    auto stepTo = [lo, hi, step, set, v0, stops](int dir) {
        int nv = std::clamp((v0 / step + dir) * step, lo, hi);
        if (!stops.empty()) {
            nv = v0;
            if (dir > 0) {
                for (size_t k = 0; k < stops.size(); ++k)
                    if (stops[k] > v0) {
                        nv = stops[k];
                        break;
                    }
            } else {
                for (size_t k = stops.size(); k-- > 0;)
                    if (stops[k] < v0) {
                        nv = stops[k];
                        break;
                    }
            }
            nv = std::clamp(nv, lo, hi);
        }
        if (nv != v0) set(nv);
    };
    hitAdd(up, [stepTo] { stepTo(1); }, L"");
    hits_.back().wheel = [stepTo](int dir) { stepTo(dir); };
    hitAdd(down, [stepTo] { stepTo(-1); }, L"");
    hits_.back().wheel = [stepTo](int dir) { stepTo(dir); };
    // The unit, then the slider.
    const int ux = ar.right + scale(6), uw = scale(44);
    c.text({ux, y, ux + uw, y + rowH}, unit ? unit : L"", kFaint, draw::kMiddle | draw::kEllipsis);
    const int sx0 = ux + uw + scale(8), sx1 = right - scale(8);
    if (sx1 > sx0) {
        const draw::Rect area{sx0 - scale(8), y, right, y + rowH};
        kitpaint::drawSliderFace(c, sx0, sx1, cy, hi > lo ? float(value - lo) / float(hi - lo) : 0.0f, hot(area));
        Hit h;
        h.r = area, h.cursor = draw::Cursor::Hand, h.name = label, h.tip = tip, h.key = std::string("row ") + id;
        h.press = [lo, hi, step, set, sx0, sx1, v0, stops](draw::Point pt) {
            const float f = std::clamp(float(pt.x - sx0) / float(std::max(1, sx1 - sx0)), 0.0f, 1.0f);
            int nv = std::clamp(lo + int(std::lround(f * float(hi - lo) / float(step))) * step, lo, hi);
            if (!stops.empty()) {
                int best = stops[0];
                for (uint16_t st : stops)
                    if (std::abs(int(st) - nv) < std::abs(best - nv)) best = st;
                nv = std::clamp(best, lo, hi);
            }
            if (nv != v0) set(nv);
        };
        h.wheel = [stepTo](int dir) { stepTo(dir); };
        hits_.push_back(h);
    }
    Hit whole;  // (the wheel anywhere on the row: the label, the number box, the unit; under the row's other parts)
    whole.r = {x, y, right, y + rowH}, whole.name = label, whole.tip = tip;
    whole.wheel = [stepTo](int dir) { stepTo(dir); };
    hits_.insert(hits_.begin() + ptrdiff_t(std::min(rowFirst, hits_.size())), whole);
    return y + rowH;
}

// A typed number: the value that shows nearest to it (a number out of the range is refused).
void NewPageView::commitBox(const std::string& id) {
    auto r = rows_.find(id);
    auto b = boxes_.find(id);
    if (r == rows_.end() || b == boxes_.end() || !b->second) return;
    const NumberRow& row = r->second;
    auto show = [&row](int v) { return row.shown ? row.shown(v) : v; };
    const std::wstring t = b->second->text();
    if (t == std::to_wstring(show(row.value))) return;  // (not changed: the value stays, also where values show the same)
    wchar_t* endp = nullptr;
    const long n = std::wcstol(t.c_str(), &endp, 10);
    const int a = show(row.lo), z = show(row.hi), mn = std::min(a, z), mx = std::max(a, z);
    if (t.empty() || !endp || *endp || n < mn || n > mx) {
        host_.message(tr(L"Type number from ") + std::to_wstring(mn) + tr(L" to ") + std::to_wstring(mx) + L" (" + row.label + L")");
        b->second->setText(L"");  // (the paint puts the value back)
        invalidate();
        return;
    }
    int best = row.lo, bd = INT_MAX;
    for (int v = row.lo; v <= row.hi; v += row.step)
        if (const int d = std::abs(show(v) - int(n)); d < bd) bd = d, best = v;
    row.set(best);
    invalidate();
}

// The widgets of the layout on the preview (their places, sizes and tips): made from the last preview's layout, not by
// the paint, so that a press finds them before the next paint.
void NewPageView::rebuildWidgets() {
    widgets_.clear();
    shownWidgets.clear();
    if (!seeded()) return;  // (Blank with no features, Copy a map: no layout)
    const MeleeLayout& L = shownLayout();
    const draw::Rect pv = previewRect;
    if (L.width <= 0 || pv.width() <= 0) return;
    const draw::Rect mb = mapBox(L.width, L.width);
    const float k = float(mb.width()) / float(L.width);
    auto toScreen = [&](float x, float y) { return draw::Point{mb.left + int(std::lround(x * k)), mb.top + int(std::lround(y * k))}; };
    const std::wstring pinned = std::wstring(L"  \x00B7  ") + tr(L"Pinned (a right-click unpins it)");
    // (first: a widget added later wins a click where they meet)
    for (int lake = 0; lake < 2; ++lake)  // (the features that the user added: high ground, lakes)
        for (const MeleePlateau& q : lake ? L.lakes : L.plateaus) {
            if (q.feature < 0) continue;
            Widget w;
            w.kind = Widget::Feature, w.index = q.feature, w.player = q.player, w.at = toScreen(q.x, q.y), w.r = scale(9);  // (its middle: the bases, ramps and the middle mark keep theirs)
            w.tip = lake ? tr(L"Lake. Drag to move, wheel to resize, right-click to remove.")
                         : tr(L"High ground. Drag to move, wheel to resize, right-click to remove.");
            widgets_.push_back(w);
            shownWidgets.push_back({(lake ? "lake" : "high") + std::to_string(q.feature) + "_" + std::to_string(q.player),
                                    {w.at.x - w.r, w.at.y - w.r, w.at.x + w.r, w.at.y + w.r}});
        }
    if (L.symmetry != MeleeSymmetry::None) {
        Widget w;
        w.kind = Widget::Center, w.at = toScreen(L.cx, L.cy), w.r = scale(9);
        w.tip = tr(L"Symmetry: ") + std::wstring(tr(widen(meleeSymmetryName(L.symmetry)))) + L". " + tr(L"A click selects the next symmetry");
        widgets_.push_back(w);
        shownWidgets.push_back({"center", {w.at.x - w.r, w.at.y - w.r, w.at.x + w.r, w.at.y + w.r}});
    }
    for (size_t i = 0; i < L.links.size(); ++i) {
        const MeleeLink& l = L.links[i];
        if (l.kind == MeleeLink::Path) continue;
        Widget w;
        w.kind = l.kind == MeleeLink::Ramp ? Widget::Ramp : Widget::Choke, w.index = int(i), w.at = toScreen(l.x, l.y), w.r = scale(10);
        w.tip = l.kind == MeleeLink::Ramp ? tr(L"Main ramp. Drag along the main's edge, wheel to set the width (") + std::to_wstring(int(l.width)) +
                                                tr(L" slopes)")
                                          : tr(L"Natural exit. Drag round the natural, wheel to set the width (") + std::to_wstring(int(l.width)) +
                                                tr(L" tiles)");
        if (l.pinned) w.tip += pinned;
        widgets_.push_back(w);
        shownWidgets.push_back({(l.kind == MeleeLink::Ramp ? "ramp" : "choke") + std::to_string(l.player), {w.at.x - w.r, w.at.y - w.r, w.at.x + w.r, w.at.y + w.r}});
    }
    for (size_t i = 0; i < L.nodes.size(); ++i) {
        const MeleeNode& n = L.nodes[i];
        const draw::Point p = toScreen(n.x, n.y);
        const int r = std::max(scale(6), int(n.radius * k));
        Widget w;
        w.kind = Widget::Node, w.index = int(i), w.at = p, w.r = std::max(scale(8), r / 2);
        w.tip = n.kind == MeleeNode::Main      ? tr(L"Main and start location. Drag to move, handle to resize.")
                : n.kind == MeleeNode::Natural ? tr(L"A natural: drag it")
                : n.kind == MeleeNode::Area    ? tr(L"Area middle. Drag to move, right-click to remove.")
                                               : tr(L"Base. Drag to move, right-click to remove.");
        if (n.pinned) w.tip += pinned;
        widgets_.push_back(w);
        shownWidgets.push_back({(n.kind == MeleeNode::Main ? "main" : n.kind == MeleeNode::Natural ? "natural" : "base" + std::to_string(n.slot) + "_") +
                                    std::to_string(n.player),
                                {p.x - w.r, p.y - w.r, p.x + w.r, p.y + w.r}});
        if (n.kind == MeleeNode::Main) {  // (the size handle: on the ring at the right)
            Widget sw;
            sw.kind = Widget::Size, sw.index = int(i), sw.at = {p.x + r, p.y}, sw.r = scale(7);
            sw.tip = tr(L"The main's size: drag it");
            widgets_.push_back(sw);
            shownWidgets.push_back({"size" + std::to_string(n.player), {sw.at.x - sw.r, sw.at.y - sw.r, sw.at.x + sw.r, sw.at.y + sw.r}});
        }
    }
    widgetsFor_ = tilesVersion;
}

// The preview: the map's tiles fitted into `pv`, the resources and starts, the widgets of the layout.
void NewPageView::paintPreview(draw::Canvas& c, draw::Rect pv) {
    c.fill(pv, RGB(0, 0, 0));  // (a picture of the game: dark in both themes)
    rebuildWidgets();
    const MeleeLayout& L = shownLayout();
    const draw::Rect mb = mapBox(std::max(1, L.width > 0 ? L.width : tilesW), std::max(1, L.width > 0 ? L.width : tilesH));
    c.pushClip(pv);
    if (tilesW > 0 && tilesH > 0) {
        const int side = pictureSide(std::min(pv.width(), pv.height()));  // (the picture at the zoom's size)
        wantSide_ = side;
        if (bitmapVersion_ != tilesVersion || bitmapW_ != side) {
            if (pixelsFor_ != tilesVersion || pixelsSide_ != side)  // (not the worker's picture: a new zoom or size, Remix's tiles)
                newpage::paintTiles(tileset, megaColor_, tileColor_, tiles, tilesW, tilesH, side, side, pixels_), pixelsFor_ = tilesVersion, pixelsSide_ = side;
            newpage::toBitmap(pixels_, side, side, bitmap_);
            bitmapVersion_ = tilesVersion, bitmapW_ = side, bitmapH_ = side;
            // (the sketch's colors: the tiles' mean color on its low ground, high ground and water)
            if (sketchKey_ == resultKey_ && sketchW_ > 0 && sketch_.size() == size_t(sketchW_ + 1) * size_t(sketchH_ + 1)) {
                uint64_t sum[3][3] = {}, count[3] = {};
                for (int y = 0; y < sketchH_; ++y)
                    for (int x = 0; x < sketchW_; ++x) {
                        const uint8_t lv = std::min<uint8_t>(2, sketch_[size_t(y) * size_t(sketchW_ + 1) + size_t(x)]);
                        const int px = (x * 2 + 1) * side / (sketchW_ * 2), py = (y * 2 + 1) * side / (sketchH_ * 2);
                        const uint32_t col = pixels_[size_t(py) * size_t(side) + size_t(px)];
                        sum[lv][0] += col >> 16 & 255, sum[lv][1] += col >> 8 & 255, sum[lv][2] += col & 255, ++count[lv];
                    }
                for (int k = 0; k < 3; ++k)
                    if (count[k] > 20) palette_[k] = uint32_t(sum[k][0] / count[k]) << 16 | uint32_t(sum[k][1] / count[k]) << 8 | uint32_t(sum[k][2] / count[k]);
            }
        }
        c.bitmap(bitmap_, {0, 0, bitmapW_, bitmapH_}, mb, true);
    }
    // While the tiles are of other choices: the sketch of the new ones (low ground, high ground and water, the cliffs
    // darker), when it came.
    if (liveOn_ && sketchKey_ == wantKey_ && sketchKey_ != resultKey_ && sketchW_ > 0 && sketch_.size() == size_t(sketchW_ + 1) * size_t(sketchH_ + 1)) {
        const int side = std::min(pv.width(), pv.height());  // (the sketch: at the fitted size, made larger by the zoom)
        if (sketchBmpVersion_ != sketchVersion_ || sketchBmpSide_ != side) {
            std::vector<uint32_t> px(size_t(side) * size_t(side));
            auto lvAt = [&](int x, int y) {
                x = std::clamp(x, 0, sketchW_), y = std::clamp(y, 0, sketchH_);
                return std::min<uint8_t>(2, sketch_[size_t(y) * size_t(sketchW_ + 1) + size_t(x)]);
            };
            for (int oy = 0; oy < side; ++oy)
                for (int ox = 0; ox < side; ++ox) {
                    const int x = ox * sketchW_ / side, y = oy * sketchH_ / side;
                    const uint8_t lv = lvAt(x, y);
                    uint32_t col = palette_[lv];
                    if (lvAt(x + 1, y) != lv || lvAt(x, y + 1) != lv) {  // (an edge: darker)
                        const uint32_t r = (col >> 16 & 255) * 3 / 5, g = (col >> 8 & 255) * 3 / 5, bl = (col & 255) * 3 / 5;
                        col = r << 16 | g << 8 | bl;
                    }
                    px[size_t(oy) * size_t(side) + size_t(ox)] = col;
                }
            newpage::toBitmap(px, side, side, sketchBmp_);
            sketchBmpVersion_ = sketchVersion_, sketchBmpSide_ = side;
        }
        c.bitmap(sketchBmp_, {0, 0, side, side}, mb, true);
    }
    struct Unclip {  // (the widgets are drawn in the preview only; the border after them)
        draw::Canvas& c;
        draw::Rect pv;
        ~Unclip() {
            c.popClip();
            c.roundBox(pv, draw::kNone, kBorder, float(scale(2)));
        }
    } unclip{c, pv};
    if (L.width <= 0) {
        if (!liveOn_ && tilesW > 0 && !result.rings.empty()) {  // (the bases of the Bases section, TER-123: as a Melee preview's)
            const float k = float(mb.width()) / float(tilesW);
            auto at = [&](float x, float y) { return draw::Point{mb.left + int(std::lround(x * k)), mb.top + int(std::lround(y * k))}; };
            for (const MeleeResult::Dot& d : result.dots) {
                const draw::Point p = at(d.x / 32, d.y / 32);
                const int r = std::max(2, int(k * (d.kind == 2 ? 1.6f : 0.6f)));
                if (d.kind == 2) c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, genpage::kPlayerColor[std::clamp(d.player, 0, 7)], RGB(255, 255, 255));
                else c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, d.kind == 1 ? RGB(60, 200, 90) : RGB(90, 170, 255), draw::kNone);
            }
            const bool drag = baseDrag_ >= 0 && baseDrag_ < int(result.rings.size()) && baseDragMoved_;
            for (const MeleeResult::Ring& g : result.rings) {  // (a ring as large as the base's ground: the player's color, or gray for no player)
                float gx = g.x, gy = g.y;
                if (drag && !baseDragSize_ && g.orbit == result.rings[size_t(baseDrag_)].orbit) {  // (the base that a drag moves, and its copies: at the mouse)
                    const MeleeResult::Ring& d = result.rings[size_t(baseDrag_)];
                    const float fx = d.flipX ? tilesW - 1 - baseDragX_ : baseDragX_, fy = d.flipY ? tilesH - 1 - baseDragY_ : baseDragY_;
                    gx = g.flipX ? tilesW - 1 - fx : fx, gy = g.flipY ? tilesH - 1 - fy : fy;
                }
                const draw::Point p = at(gx + 0.5f, gy + 0.5f);
                const bool sized = drag && baseDragSize_ && g.orbit == result.rings[size_t(baseDrag_)].orbit;  // (the size that a drag of the handle sets)
                const int r = std::max(scale(6), int((sized ? baseDragR_ : g.radius) * k));
                shownWidgets.push_back({"ring" + std::to_string(g.orbit) + "_" + std::to_string(int(g.flipX) + 2 * int(g.flipY)), {p.x - r / 2, p.y - r / 2, p.x + r / 2, p.y + r / 2}});
                // (a player's main: the player's color; an expansion is no player's: the neutral color)
                const COLORREF col = g.kind == 0 && g.player >= 0 ? genpage::kPlayerColor[std::clamp(g.player, 0, 7)] : RGB(190, 190, 190);
                c.ring({p.x - r, p.y - r, p.x + r, p.y + r}, col, std::max(1, scale(2)), draw::LineStyle::Solid);
                const draw::Point h{p.x + r, p.y};  // (the size handle: on the ring at the right)
                c.fill({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, RGB(255, 255, 255));
                c.frame({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, col, 1);
            }
            return;
        }
        if (!liveOn_ && tilesW > 0)  // (the terrain types: Shapes' start locations, one on each base)
            for (const MeleeResult::Dot& d : result.dots) {
                const float k = float(mb.width()) / float(tilesW);
                const draw::Point p{mb.left + int(std::lround(d.x / 32 * k)), mb.top + int(std::lround(d.y / 32 * k))};
                const int r = std::max(2, int(k * 1.6f));
                c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, genpage::kPlayerColor[std::clamp(d.player, 0, 7)], RGB(255, 255, 255));
            }
        return;
    }
    const float k = float(mb.width()) / float(L.width);
    auto toScreen = [&](float x, float y) { return draw::Point{mb.left + int(std::lround(x * k)), mb.top + int(std::lround(y * k))}; };
    // The resources and the starts (from the last preview; while the live layout shows, the starts at the mains).
    if (liveOn_) {
        for (const MeleeNode& n : L.nodes)
            if (n.kind == MeleeNode::Main) {
                const draw::Point p = toScreen(n.x, n.y);
                const int r = std::max(2, int(k * 1.6f));
                c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, genpage::kPlayerColor[std::clamp(n.player, 0, 7)], RGB(255, 255, 255));
            }
    }
    for (const MeleeResult::Dot& d : liveOn_ ? std::vector<MeleeResult::Dot>{} : result.dots) {
        const draw::Point p = toScreen(d.x / 32, d.y / 32);
        const int r = std::max(2, int(k * (d.kind == 2 ? 1.6f : 0.6f)));
        if (d.kind == 2) c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, genpage::kPlayerColor[std::clamp(d.player, 0, 7)], RGB(255, 255, 255));
        else c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, d.kind == 1 ? RGB(60, 200, 90) : RGB(90, 170, 255), draw::kNone);
    }
    // The symmetry's axes (mirrors) or middle (turns).
    const draw::Point mid = toScreen(L.cx, L.cy);
    const COLORREF axis = RGB(255, 255, 255);
    if (L.symmetry == MeleeSymmetry::MirrorLeftRight || L.symmetry == MeleeSymmetry::MirrorBoth)
        c.line(mid.x, mb.top, mid.x, mb.bottom, axis, 1, draw::LineStyle::Dash);
    if (L.symmetry == MeleeSymmetry::MirrorTopBottom || L.symmetry == MeleeSymmetry::MirrorBoth)
        c.line(mb.left, mid.y, mb.right, mid.y, axis, 1, draw::LineStyle::Dash);
    if (L.symmetry != MeleeSymmetry::None) c.ellipse({mid.x - scale(6), mid.y - scale(6), mid.x + scale(6), mid.y + scale(6)}, RGB(30, 30, 30), axis);
    // The links: the main's ramp and the natural's choke (a diamond and a bar), with their width.
    for (size_t i = 0; i < L.links.size(); ++i) {
        const MeleeLink& l = L.links[i];
        if (l.kind == MeleeLink::Path) continue;
        const draw::Point p = toScreen(l.x, l.y);
        const int r = scale(7);
        const COLORREF col = genpage::kPlayerColor[std::clamp(l.player, 0, 7)];
        if (l.kind == MeleeLink::Ramp) {
            const draw::Point d[4] = {{p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, {p.x - r, p.y}};
            c.polygon(d, 4, col, RGB(255, 255, 255));
        } else {
            const int hw = std::max(r, int(l.width * k / 2));  // (as wide as the choke)
            const draw::Point a{int(p.x - l.dy * hw), int(p.y + l.dx * hw)}, b{int(p.x + l.dy * hw), int(p.y - l.dx * hw)};
            c.line(a.x, a.y, b.x, b.y, RGB(255, 255, 255), std::max(3, scale(4)));
            c.line(a.x, a.y, b.x, b.y, col, std::max(1, scale(2)));
        }
        if (l.pinned) c.icon({p.x + r - scale(2), p.y - r - scale(10), p.x + r + scale(10), p.y - r + scale(2)}, int(UiIcon::Pin), RGB(255, 255, 255), scale(12));
    }
    // The features that the user added: a ring as large as each, with its picture.
    for (int lake = 0; lake < 2; ++lake)
        for (const MeleePlateau& q : lake ? L.lakes : L.plateaus) {
            if (q.feature < 0) continue;
            const draw::Point p = toScreen(q.x, q.y);
            const int r = std::max(scale(6), int(q.radius * k));
            const COLORREF col = lake ? RGB(110, 180, 255) : RGB(225, 190, 120);
            c.ring({p.x - r, p.y - r, p.x + r, p.y + r}, col, std::max(1, scale(2)), draw::LineStyle::Solid);
            c.icon({p.x - scale(8), p.y - scale(8), p.x + scale(8), p.y + scale(8)}, int(lake ? UiIcon::GenLake : UiIcon::GenPlateau), col, scale(16));
        }
    // The bases: a ring as large as their open ground, in the player's color; a main has a size handle.
    for (size_t i = 0; i < L.nodes.size(); ++i) {
        const MeleeNode& n = L.nodes[i];
        const draw::Point p = toScreen(n.x, n.y);
        const int r = std::max(scale(6), int(n.radius * k));
        const COLORREF col = genpage::nodeColor(L, n);
        c.ring({p.x - r, p.y - r, p.x + r, p.y + r}, col, std::max(1, scale(2)), n.kind == MeleeNode::Base || n.kind == MeleeNode::Area ? draw::LineStyle::Dash : draw::LineStyle::Solid);
        if (n.pinned) c.icon({p.x - scale(6), p.y - scale(6), p.x + scale(6), p.y + scale(6)}, int(UiIcon::Pin), RGB(255, 255, 255), scale(12));
        if (n.kind == MeleeNode::Main) {  // (the size handle: on the ring at the right)
            const draw::Point h{p.x + r, p.y};
            c.fill({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, RGB(255, 255, 255));
            c.frame({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, col, 1);
        }
    }
}

// Remix (TER-116): while the remix is made, a bar at the bottom of the preview: the part of the map's tiles that have
// their value (the tiles show in the preview as they come), the try after the first, the time, and Stop (its tiles so
// far stay). As the Remix brush's bar on the map (core/remix_tool.inc).
// The one place that says a preview is being made (no other text does): every other source shows "Generating..." in a
// small bar at the same place, from half a second after the preview started (a quick preview shows nothing).
void NewPageView::paintProgress(draw::Canvas& c, draw::Rect pv) {
    if (!running_ || userStop_) return;
    if (draw::Host* h = host(); h && !progressTimer_)  // (the time goes on when no new tiles come)
        progressTimer_ = h->timer(250, [this] {
            progressTimer_ = 0;
            invalidate();
        });
    if (settings.kind != 3) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart_).count() < 0.5) return;
        const std::wstring text = tr(L"Generating\x2026");
        const int h2 = scale(30), w2 = c.measure(text) + scale(36);
        const draw::Rect pill{(pv.left + pv.right - w2) / 2, pv.bottom - scale(16) - h2, (pv.left + pv.right + w2) / 2, pv.bottom - scale(16)};
        c.roundBox(pill, kPanel, kBorderStrong, float(h2 / 2));
        c.text(pill, text, kText, draw::kCenter | draw::kMiddle);
        return;
    }
    const int bh = scale(40), pad = scale(5), w = std::min(pv.width() - scale(32), scale(440));
    if (w < scale(220)) return;
    const int x = (pv.left + pv.right - w) / 2, y = pv.bottom - scale(16) - bh;
    const draw::Rect bar{x, y, x + w, y + bh};
    c.roundBox(bar, kPanel, kBorderStrong, float(bh / 2));
    const int done = remixProgress_.done.load(std::memory_order_relaxed), total = remixProgress_.total.load(std::memory_order_relaxed);
    const int attempt = remixProgress_.attempt.load(std::memory_order_relaxed);
    wchar_t m[160];
    if (total <= 0) std::swprintf(m, 160, L"%ls", tr(L"Reading the map\x2026"));
    else if (attempt > 1) std::swprintf(m, 160, tr(L"Remixing\x2026 %d%%, try %d"), std::clamp(int(int64_t(done) * 100 / total), 0, 100), attempt);
    else std::swprintf(m, 160, tr(L"Remixing\x2026 %d%%"), std::clamp(int(int64_t(done) * 100 / total), 0, 100));
    const draw::Rect stop{bar.right - pad - scale(76), y + pad, bar.right - pad, bar.bottom - pad};
    const draw::Rect text{x + scale(18), y, stop.left - scale(10), bar.bottom - scale(4)};
    wchar_t t[32];
    const int secs = int(std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart_).count());
    if (secs >= 1) std::swprintf(t, 32, L"%d s", secs);
    else t[0] = 0;  // (the first second: no time)
    const int tw = c.measure(t);
    c.text({text.left, text.top, text.right - tw - scale(8), text.bottom}, m, kText, draw::kMiddle | draw::kEllipsis);
    c.text(text, t, kDim, draw::kMiddle | draw::kRight);
    const draw::Rect track{x + bh / 2, bar.bottom - scale(6), bar.right - bh / 2, bar.bottom - scale(3)};
    const float rr = float((track.bottom - track.top) / 2);
    c.roundBox(track, kBorder, draw::kNone, rr);
    const int fill = track.left + int(int64_t(track.right - track.left) * std::clamp(done, 0, std::max(1, total)) / std::max(1, total));
    if (total > 0 && fill > track.left) c.roundBox({track.left, track.top, fill, track.bottom}, kAccent, draw::kNone, rr);
    const bool over = hot(stop);
    c.roundBox(stop, over ? kCtlHot : kCtl, draw::kNone, float(stop.height() / 2));
    const std::wstring label = tr(L"Stop");
    const int iw = scale(16), gap = scale(6), lw = iw + gap + c.measure(label), lx = (stop.left + stop.right - lw) / 2;
    c.icon({lx, stop.top, lx + iw, stop.bottom}, int(UiIcon::Stop), kText, iw);
    c.text({lx + iw + gap, stop.top, stop.right, stop.bottom}, label, kText, draw::kMiddle);
    hitAdd(stop, [this] { stopRemix(); }, L"Stop the remix. Its tiles so far stay in the preview.");
    hits_.back().name = L"Stop";
}

// The preview's zoom buttons, at its bottom right: Zoom out, Zoom in (the wheel on the preview zooms too; a drag of the
// zoomed map moves it).
void NewPageView::zoomButtons(draw::Canvas& c, draw::Rect pv) {
    const int b = scale(26), g = scale(4);
    const struct {
        UiIcon icon;
        int dir;
        const wchar_t* tip;
        const char* name;
    } zs[2] = {{UiIcon::ZoomOut, -1, L"Zoom out", "zoomout"}, {UiIcon::ZoomIn, 1, L"Zoom in (or the wheel; drag the map to move it)", "zoomin"}};
    for (int k = 0; k < 2; ++k) {
        const draw::Rect r{pv.right - scale(8) - (2 - k) * b - (1 - k) * g, pv.bottom - scale(8) - b, pv.right - scale(8) - (1 - k) * (b + g), pv.bottom - scale(8)};
        const bool enabled = zs[k].dir > 0 ? zoom < 8 : zoom > 1;
        c.roundBox(r, hot(r) && enabled ? kCtlHot : kCtl, kBorder, float(scale(4)));
        c.icon({r.left + (b - scale(16)) / 2, r.top + (b - scale(16)) / 2, r.left + (b + scale(16)) / 2, r.top + (b + scale(16)) / 2}, int(zs[k].icon),
               enabled ? kText : kFaint, scale(16));
        const int dir = zs[k].dir;
        hitAdd(r, enabled ? std::function<void()>([this, dir] { zoomBy(dir > 0 ? 1.25f : 0.8f, {-1, -1}); }) : nullptr, zs[k].tip, enabled ? draw::Cursor::Hand : draw::Cursor::Arrow);
        hits_.back().name = zs[k].tip;
        shownChoices.push_back({zs[k].name, r});
    }
}

// The terrain layers' shares as one bar: each layer that is on, in its terrain's color, as wide as its amount; the rest
// is the ground. Returns the bottom.
int NewPageView::layerShares(draw::Canvas& c, int x, int y, int right) {
    const int h = scale(18), w = right - x;
    // (a field of the water or the high ground, where the features or the image put them: no row, no part)
    auto lockedLayer = [this](const MeleeSettings::Layer& L) {
        if (settings.kind > 2 && settings.kind != 5) return false;
        for (const GenTerrain& g : roles)
            if (g.id == L.terrain) return g.role == GenTerrain::Sea || g.role == GenTerrain::High;
        return false;
    };
    int total = 0;
    for (const MeleeSettings::Layer& L : settings.layers)
        if (L.on && !lockedLayer(L)) total += L.amount;
    const int whole = std::max(100, total);
    const draw::Rect bar{x, y + scale(2), right, y + scale(2) + h};
    c.fill(bar, roles.empty() ? kPanel : terrainColor(roles.front().id));  // (the ground)
    hitAdd(bar, nullptr, tr(L"The share of the map that each field asks for. The rest is the ground."), draw::Cursor::Arrow);  // (under the handles)
    int at = 0;
    struct Grip {
        int x;
        bool over;
    };
    std::vector<Grip> grips;
    for (size_t i = 0; i < settings.layers.size(); ++i) {
        const MeleeSettings::Layer& L = settings.layers[i];
        if (!L.on || L.amount <= 0 || lockedLayer(L)) continue;
        const int x0 = x + w * at / whole, x1 = x + w * (at + L.amount) / whole;
        c.fill({x0, bar.top, x1, bar.bottom}, terrainColor(L.terrain));
        at += L.amount;
        // The handle at the part's right end: a drag makes the part larger or smaller (the field's amount).
        const draw::Rect gr{x1 - scale(6), bar.top - scale(3), x1 + scale(6), bar.bottom + scale(3)};
        grips.push_back({x1, hot(gr)});
        Hit g;
        g.r = gr, g.cursor = draw::Cursor::SizeWE, g.name = L"Field: amount", g.key = "share " + std::to_string(i);
        for (const GenTerrain& t : roles)
            if (t.id == L.terrain) g.tip = std::wstring(tr(widen(t.name))) + L" " + std::to_wstring(L.amount) + L"%";
        g.press = [this, i, x0, w, whole](draw::Point pt) {
            const int v = std::clamp(int(std::lround(double(pt.x - x0) * whole / std::max(1, w))), 1, 60);
            if (i < settings.layers.size() && settings.layers[i].amount != v) settings.layers[i].amount = v, changed();
        };
        g.wheel = [this, i](int dir) {
            if (i < settings.layers.size()) settings.layers[i].amount = std::clamp(settings.layers[i].amount + dir, 1, 60), changed();
        };
        hits_.push_back(g);
    }
    c.frame(bar, kBorder, 1);
    for (const Grip& g : grips) {  // (a light bar with a dark edge, over the parts)
        const int hw = std::max(1, scale(2));
        c.roundBox({g.x - hw - 1, bar.top - scale(3), g.x + hw + 1, bar.bottom + scale(3)}, g.over ? kAccentBright : RGB(235, 235, 235), kBg, float(hw));
    }
    // The columns' names, over the rows' controls (as layerRows places them).
    const int ty = bar.bottom + scale(6), th = scale(18), iconW = scale(24), gx0 = right - 3 * iconW - scale(4) - scale(52);
    const int ex1 = gx0 - scale(8), ex0 = ex1 - scale(56), sx1 = ex0 - scale(12), sx0 = sx1 - 5 * scale(15), nx1 = sx0 - scale(10);
    const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
    c.text({x, ty, x + scale(160), ty + th}, tr(L"Terrain"), kFaint, draw::kMiddle);
    c.text({x + scale(170), ty, nx1, ty + th}, tr(L"Amount"), kFaint, draw::kMiddle);
    c.text({sx0, ty, sx1, ty + th}, tr(L"Size"), kFaint, draw::kMiddle);
    c.text({ex0, ty, ex1, ty + th}, tr(L"Edges"), kFaint, draw::kMiddle);
    c.setFont(of);
    return ty + th;
}
