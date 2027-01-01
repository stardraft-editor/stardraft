// The Inspector (OBJ-115; portable, core.inc): what is selected on the map and its properties, in a panel beside the map.
// A change applies as it is made, to every selected thing, as one undo step; what the selected things do not have in common
// shows as Mixed. With nothing selected it shows the map: its name and size, its players and its resources.
// The program (sdl_inspector.inc) gives the pictures and calls sync() after each frame of the map; the panel's place is the
// layout's. Unit properties, Location properties and Sprite properties edit the same values in windows of their own: Edit
// properties, under the rows, opens the one for what shows (OBJ-125).


// What the Inspector shows for the map with nothing selected: made again only when the map changed.
struct InspectorMap {
    struct Player {
        int player = 0, units = 0, start = -1;  // (start: the index of its start location in units(), -1: none)
    };
    std::vector<Player> players;            // the players with units or a start location
    int fields = 0, geysers = 0;            // the mineral fields, the vespene geysers
    uint64_t minerals = 0, gas = 0;         // what they hold
    int neutral = 0;                        // the other units of no player
};
inline InspectorMap inspectorMapOf(const Editor& ed) {
    InspectorMap m;
    std::map<int, InspectorMap::Player> players;
    for (int i = 0; i < int(ed.units().size()); ++i) {
        const Unit& u = ed.units()[size_t(i)];
        if (u.type >= 176 && u.type <= 178) {
            ++m.fields, m.minerals += u.resources;
        } else if (u.type == 188) {
            ++m.geysers, m.gas += u.resources;
        } else if (u.owner >= 8 && u.type != 214) {
            ++m.neutral;
        } else if (u.owner < 12) {
            InspectorMap::Player& p = players[u.owner];
            p.player = u.owner;
            if (u.type == 214) p.start = i;
            else ++p.units;
        }
    }
    for (const auto& [k, p] : players) m.players.push_back(p);
    return m;
}

class InspectorView final : public draw::View {
public:
    enum class Kind { None, Map, Units, Locations, Sprites, Doodads, Terrain, Elements };

    // The picture of what is selected (the palette's), and the type's page in Data or Map data. The program sets them.
    std::function<void(draw::Canvas&, draw::Rect, Mode, int value, int owner)> paintPicture;
    std::function<void(int type)> openType;
    std::function<void()> openProperties;  // the properties of what is selected, or of the map

    InspectorView() {
        using stardraft::kit::LabelTone;
        scroll_.setContent(&body_);
        add(scroll_, {});
        add(edit_, {});
        edit_.setVisible(false);
        edit_.setText(tr(L"Edit properties")), edit_.onClick = [this] {
            flush();
            if (kind_ == Kind::Elements) elementsDo(ElementsDo::Open);
            else if (openProperties && hasProperties()) openProperties();
        };
        add(gElementsLook, {}), gElementsLook.setVisible(false);  // (Elements mode: core/views_elements_panel.inc)
        add(triggers_, {}), triggers_.setVisible(false);
        gElementsTriggers = &triggers_;
        triggers_.setText(tr(L"Add triggers")), triggers_.onClick = [this] { flush(), elementsDo(ElementsDo::Triggers); };
        body_.owner = this;
        body_.add(form_, {});
        form_.setLabelWidth(92);
        const std::wstring mixed = tr(L"Mixed");
        for (stardraft::kit::TextField* f : numbers()) {
            f->setFilter([](wchar_t c) { return c >= L'0' && c <= L'9'; });
            f->setMaxLength(9), f->setAlignRight(true), f->setPlaceholder(mixed);
            f->onEnter = [this, f] { commit(*f), shellFocusView(); };  // (the map has the keyboard again: Ctrl+Z, Del, the arrows)
            f->onFocusLost = [this, f] { commit(*f); };
        }
        name_.setMaxLength(200);
        name_.onEnter = [this] { commit(name_), shellFocusView(); };
        name_.onFocusLost = [this] { commit(name_); };
        owner_.setPlaceholder(mixed);
        owner_.onChange = [this](int p) { setOwner(p); };
        for (int b = 0; b < 5; ++b) state_[b].setPlainLabel(true), state_[b].onChange = [this, b](bool on) { setState(b, on); };
        for (int k = 0; k < 6; ++k) {
            elev_[k].setPlainLabel(true), elev_[k].setLabel(tr(kElevationNames[k]));
            elev_[k].onChange = [this, k](bool on) { setElevation(k, on); };
        }
        disabled_.setLabel(tr(L"Disabled")), disabled_.setPlainLabel(true);
        disabled_.onChange = [this](bool on) { setDisabled(on); };
        link_.setText(tr(L"Link selected units")), link_.onClick = [this] { linkUnits(); };
        jump_.setText(tr(L"Go to linked unit")), jump_.onClick = [this] { goToLinked(); };
        type_.onClick = [this] {
            if (openType && !units_.empty()) openType(first_.type);
        };
    }
    ~InspectorView() override {
        remove(gElementsLook);
        form_.clear();
        scroll_.setContent(nullptr);
    }

    // The selection or the map changed: what shows is made again. (A call with nothing new does nothing.)
    void sync() {
        Editor* ed = editor();
        std::optional<stardraft::HistoryLook::On> past;  // (an earlier point on the timeline: that map, as the map view shows)
        if (ed && !ed->looking()) past.emplace(*ed, timelineLook());
        const Key k = keyNow();
        if (k == key_) return;
        const bool other = !k.sameThings(key_);
        key_ = k;
        rebuild(other);
    }
    Kind kind() const { return kind_; }
    // A value that is being typed goes into the map now (the mode changes, the map is saved, another tab shows).
    void flush() {
        if (kind_ == Kind::Elements) return gElementsLook.flush();
        for (const Row& r : rows_)
            if (auto* f = dynamic_cast<stardraft::kit::TextField*>(r.field); f && f->hasFocus()) return commit(*f);
    }
    // For the tests: the state as a line.
    std::wstring stateLine() const {
        std::wstring s = headline_ + L" | " + subline_;
        if (edit_.visible()) {
            const draw::Point o = edit_.origin();
            s += L" | edit@" + std::to_wstring(o.x + edit_.width() / 2) + L"," + std::to_wstring(o.y + edit_.height() / 2);
        }
        const auto field = [&](const wchar_t* n, const stardraft::kit::TextField& f) {
            if (f.parent() == &form_) s += std::wstring(L" | ") + n + L" " + (f.text().empty() ? L"(mixed)" : f.text());
        };
        if (kind_ == Kind::Map) {
            s += L" | players " + std::to_wstring(map_.players.size());
            return s + L" | fields " + std::to_wstring(map_.fields) + L" | geysers " + std::to_wstring(map_.geysers);
        }
        if (owner_.parent() == &form_) s += L" | owner " + (owner_.value() < 0 ? std::wstring(L"(mixed)") : std::to_wstring(owner_.value() + 1));
        field(L"hp", hp_), field(L"shields", shields_), field(L"energy", energy_), field(L"resources", resources_), field(L"hangar", hangar_);
        field(L"x", x_), field(L"y", y_), field(L"name", name_);
        for (int e = 0; e < 4; ++e) field(L"edge", edge_[e]);
        return s;
    }

    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kBg); }
    void resized() override { place(); }
    std::wstring feedbackName(draw::Point) override { return tr(L"Inspector"); }

private:
    // What is shown: another value of any of these shows something else.
    struct Key {
        const Editor* ed = nullptr;
        uint64_t revision = 0;
        uint64_t past = 0;  // the earlier state on the timeline that shows (0: the map as it is now)
        Mode mode = Mode::Units;
        std::vector<int> things;
        Rect box{};
        bool held = false, mod = false;
        std::string elements;  // (Elements mode: elementsInspected())
        bool operator==(const Key& o) const { return sameThings(o) && revision == o.revision && past == o.past; }
        bool sameThings(const Key& o) const {
            return ed == o.ed && mode == o.mode && things == o.things && box.left == o.box.left && box.top == o.box.top && box.right == o.box.right &&
                   box.bottom == o.box.bottom && held == o.held && mod == o.mod && elements == o.elements;
        }
    };
    // The content that scrolls: the header, the rows and, for the map, the painted lines.
    struct Body final : draw::View {
        InspectorView* owner = nullptr;
        void paint(draw::Canvas& c) override { owner->paintBody(c); }
        bool mouse(const draw::MouseEvent& e) override { return owner->bodyMouse(e); }
        draw::Cursor cursor(draw::Point p) override { return owner->playerAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
        std::wstring tip(draw::Point p) override { return owner->playerAt(p) >= 0 ? tr(L"Go to its start location, or its first unit") : std::wstring(); }
    };

    static constexpr int kPad = 8, kIcon = 40, kLineH = 22;

    std::vector<stardraft::kit::TextField*> numbers() {
        return {&hp_, &shields_, &energy_, &resources_, &hangar_, &x_, &y_, &edge_[0], &edge_[1], &edge_[2], &edge_[3]};
    }
    static Editor* editor() {
        AppState& app = shellState();
        return app.ed && app.ed->isOpen() ? app.ed.get() : nullptr;
    }
    Key keyNow() const {
        Key k;
        const AppState& app = shellState();
        const Editor* ed = editor();
        if (!ed) return k;
        k.ed = ed, k.revision = ed->revision(), k.mode = app.mode, k.held = mapHeld(), k.mod = modTab();
        if (ed->looking()) return k.past = ed->stateId(), k;  // (the selection is of the map of now: the Inspector shows the earlier map)
        switch (app.mode) {
        case Mode::Units: k.things = ed->selection(); break;
        case Mode::Locations: k.things = ed->selectedLocations(); break;
        case Mode::Sprites: k.things = app.selSprites; break;
        case Mode::Doodads: k.things = app.selDoodads; break;
        case Mode::Terrain:
            if (app.hasTerrainSel) k.box = app.terrainSel, k.things = {int(terrainSelCount())};
            break;
        case Mode::Elements: k.elements = elementsInspected(); break;
        default: break;
        }
        return k;
    }

    // Can the shown things change now? Not in a live game or an earlier state, and not when the map changed after they were
    // read (their numbers could be other things').
    bool canEdit() const {
        const Editor* ed = editor();
        return ed && ed == key_.ed && ed->revision() == key_.revision && !mapHeld();
    }
    // Is there a properties window or page for what shows? (Doodads and tiles have none; several locations have no values in common.)
    bool hasProperties() const {
        if (!canEdit()) return false;
        switch (kind_) {
        case Kind::Map:
        case Kind::Units:
        case Kind::Sprites: return true;
        case Kind::Elements: return gElem.selected.size() == 1;
        case Kind::Locations: return location_ >= 0;
        default: return false;
        }
    }
    void edited(const std::wstring& message) {
        AppState& app = shellState();
        updateTitle();
        app.dirty = true;
        invalidateMapView();
        if (!message.empty()) setMessage(message);
        sync();
    }
    std::wstring unitsMessage() const {
        return units_.size() == 1 ? tr(L"Changed the unit") : tr(L"Changed the selected units");
    }

    // --- What shows ----------------------------------------------------------------------------------------------------

    void rebuild(bool other) {
        const AppState& app = shellState();
        const Editor* ed = editor();
        units_.clear(), sprites_.clear(), location_ = -1;
        headline_.clear(), subline_.clear(), picture_ = {-1, 0};
        rows_.clear();
        if (!ed) kind_ = Kind::None;
        else if (app.mode == Mode::Units && !key_.things.empty()) showUnits(*ed);
        else if (app.mode == Mode::Locations && !key_.things.empty()) showLocations(*ed);
        else if (app.mode == Mode::Sprites && !key_.things.empty()) showSprites(*ed);
        else if (app.mode == Mode::Doodads && !key_.things.empty()) showDoodads(*ed);
        else if (app.mode == Mode::Terrain && !key_.things.empty()) showTerrain(*ed);
        else if (!key_.elements.empty()) kind_ = Kind::Elements, std::tie(headline_, subline_) = elementsInspectedHead();
        else {
            kind_ = Kind::Map;
            map_ = inspectorMapOf(*ed);
            headline_ = widen(ed->scenarioName());
            if (headline_.empty()) headline_ = tr(L"Map");
            subline_ = std::to_wstring(ed->width()) + L" x " + std::to_wstring(ed->height()) + L"  \x00b7  " + std::wstring(tr(kTilesetNames[ed->era() & 7]));
        }
        // The rows: the same ones keep their fields (and the keyboard); others are placed again.
        std::vector<const draw::View*> views;
        for (const Row& r : rows_) views.push_back(r.field);
        if (views != shown_) {
            shown_ = views;
            form_.clear();
            for (const Row& r : rows_) form_.addRow(r.label, *r.field);
        }
        form_.setVisible(!rows_.empty());
        for (const Row& r : rows_)
            if (auto* f = dynamic_cast<stardraft::kit::TextField*>(r.field)) {
                if (other || !f->hasFocus() || f->text() == r.was) f->setText(r.text);
                f->setReadOnly(key_.held);
            }
        owner_.setEnabled(!key_.held);
        hot_ = -1;
        place();
        if (other) scroll_.setOffset(0, 0);
        invalidate();
    }
    struct Row {
        std::wstring label;
        draw::View* field = nullptr;
        std::wstring text, was;  // (a text field's)
    };
    void row(const wchar_t* label, draw::View& field) { rows_.push_back({*label ? tr(label) : std::wstring(), &field, {}, {}}); }
    // A number that all of `v` have, or an empty field (Mixed).
    void numberRow(const wchar_t* label, stardraft::kit::TextField& f, const std::set<uint32_t>& v) {
        if (v.empty()) return;
        row(label, f);
        rows_.back().text = v.size() == 1 ? std::to_wstring(*v.begin()) : std::wstring();
    }
    void ownerItems(int most) {
        std::vector<stardraft::kit::DropdownItem> items = playerDropdownItems(std::max(ownerChoices(), most + 1));
        bool same = items.size() == owner_.items().size();
        for (size_t i = 0; same && i < items.size(); ++i) same = items[i].swatch == owner_.items()[i].swatch;
        if (!same) owner_.setItems(std::move(items));
    }

    void showUnits(const Editor& ed) {
        kind_ = Kind::Units;
        for (int i : key_.things)
            if (i >= 0 && i < int(ed.units().size())) units_.push_back(i);
        if (units_.empty()) return void(kind_ = Kind::None);
        first_ = ed.units()[size_t(units_.front())];
        std::set<int> types, owners;
        std::set<uint32_t> hp, shields, energy, resources, hangar;
        uint16_t valid = 0, on = 0, off = 0;
        for (int i : units_) {
            const Unit& u = ed.units()[size_t(i)];
            types.insert(u.type), owners.insert(u.owner);
            if (u.validProps & UnitProp::HitPoints) hp.insert(u.hitPoints);
            if (u.validProps & UnitProp::Shields) shields.insert(u.shields);
            if (u.validProps & UnitProp::Energy) energy.insert(u.energy);
            if (u.validProps & UnitProp::Resources) resources.insert(u.resources);
            if (u.validProps & UnitProp::Hangar) hangar.insert(u.hangar);
            const uint16_t can = key_.mod ? uint16_t(0x1F) : u.validState;
            valid |= can, on |= uint16_t(can & u.state), off |= uint16_t(can & ~u.state);
        }
        picture_ = {first_.type, first_.owner};
        const bool single = units_.size() == 1;
        if (single) {
            headline_ = unitDisplayName(first_.type);
            subline_ = L"#" + std::to_wstring(first_.type) + L"  \x00b7  " + tr(L"Serial ") + std::to_wstring(first_.serial);
        } else {
            headline_ = std::to_wstring(units_.size()) + tr(L" units selected");
            subline_ = types.size() == 1 ? unitDisplayName(first_.type) : std::to_wstring(types.size()) + tr(L" unit types");
        }
        ownerItems(*owners.rbegin());
        owner_.setValue(owners.size() == 1 ? *owners.begin() : -1);
        row(L"Owner", owner_);
        numberRow(L"Hit points (%)", hp_, hp), numberRow(L"Shields (%)", shields_, shields), numberRow(L"Energy (%)", energy_, energy);
        numberRow(L"Resources", resources_, resources), numberRow(L"Hangar", hangar_, hangar);
        if (single) numberRow(L"X (pixels)", x_, {first_.x}), numberRow(L"Y (pixels)", y_, {first_.y});
        static const int order[5] = {4, 1, 3, 0, 2};  // (as Unit properties: Invincible, Burrowed, Hallucinated, Cloaked, Lifted)
        for (int b : order) {
            if (!(valid >> b & 1)) continue;
            const bool mixed = (on >> b & 1) && (off >> b & 1);
            state_[b].setLabel(std::wstring(tr(key_.mod ? kModStateNames[b] : kUnitStateNames[b])) + (mixed ? L"  (" + std::wstring(tr(L"Mixed")) + L")" : std::wstring()));
            state_[b].setTip(key_.mod ? std::wstring(tr(kModStateTips[b])) : std::wstring());
            state_[b].setOn((on >> b & 1) && !mixed), state_[b].setEnabled(!key_.held);
            row(L"", state_[b]);
        }
        if (units_.size() == 2 && ed.canLinkUnits(units_[0], units_[1]) && !key_.held) row(L"", link_);
        if (single && ed.linkedUnit(units_[0]) >= 0) row(L"", jump_);
        if (types.size() == 1 && first_.type != 214) {
            type_.setText(tr(activeProject() || modTab() ? L"Edit unit type in Data" : L"Edit unit type in Map data"));
            row(L"", type_);
        }
    }

    void showLocations(const Editor& ed) {
        kind_ = Kind::Locations;
        if (key_.things.size() > 1) {
            headline_ = std::to_wstring(key_.things.size()) + tr(L" locations selected");
            return;
        }
        location_ = key_.things.front();
        if (!ed.locationUsed(location_)) return void(kind_ = Kind::None);
        headline_ = widen(ed.locationName(location_));
        const Rect e = ed.locationEdges(location_);
        const int w = std::abs(e.right - e.left), h = std::abs(e.bottom - e.top);
        wchar_t buf[128];
        std::swprintf(buf, 128, tr(L"ID %d  \x00b7  %.4g x %.4g tiles"), location_ + 1, w / 32.0, h / 32.0);
        subline_ = buf;
        if (const int t = locationTypeOf(e)) subline_ += L"  \x00b7  " + std::wstring(tr(kLocationTypes[t]));
        row(L"Name", name_), rows_.back().text = headline_;
        if (location_ == kAnywhereLocation) return;
        const int edges[4] = {e.left, e.top, e.right, e.bottom};
        for (int k = 0; k < 4; ++k) numberRow(kEdgeNames[k], edge_[k], {uint32_t(std::max(0, edges[k]))});
        const uint16_t excluded = ed.locationElevation(location_);
        for (int k = 0; k < 6; ++k) {
            elev_[k].setOn(!(excluded >> k & 1)), elev_[k].setEnabled(!key_.held);
            row(k ? L"" : L"Elevations", elev_[k]);
        }
    }

    void showSprites(const Editor& ed) {
        kind_ = Kind::Sprites;
        std::set<int> owners, ids;
        size_t off = 0, units = 0;
        for (int i : key_.things) {
            if (i < 0 || i >= int(ed.sprites().size())) continue;
            const MapSprite& s = ed.sprites()[size_t(i)];
            units += !(s.flags & SpriteFlag::DrawAsSprite);
            sprites_.push_back(i), owners.insert(s.owner), ids.insert(int(mapSpriteKey(s)));
            off += (s.flags & SpriteFlag::Disabled) != 0;
        }
        if (sprites_.empty()) return void(kind_ = Kind::None);
        const MapSprite& s = ed.sprites()[size_t(sprites_.front())];
        const bool unit = !(s.flags & SpriteFlag::DrawAsSprite), single = sprites_.size() == 1;
        const std::wstring name = (unit ? unitDisplayName(s.id) : entryName("sprites", s.id)) + L"  #" + std::to_wstring(s.id);
        picture_ = {unit ? kUnitSpriteValue + int(s.id) : int(s.id), s.owner};
        headline_ = single ? name : std::to_wstring(sprites_.size()) + tr(L" sprites selected");
        if (!single) subline_ = ids.size() == 1 ? name : std::to_wstring(ids.size()) + tr(L" sprite types");
        ownerItems(std::min(*owners.rbegin(), 11));
        owner_.setValue(owners.size() == 1 ? std::min(*owners.begin(), 11) : -1);
        row(L"Owner", owner_);
        if (single) numberRow(L"X (pixels)", x_, {s.x}), numberRow(L"Y (pixels)", y_, {s.y});
        disabled_.setTip(spriteDisabledTip(unit ? int(s.id) : -1));
        disabled_.setOn(off == sprites_.size()), disabled_.setEnabled(!key_.held);
        if (units || off) row(L"", disabled_);  // (plain sprites: the game ignores it, so only to take it away)
    }

    void showDoodads(const Editor& ed) {
        kind_ = Kind::Doodads;
        std::set<int> ids;
        int first = -1;
        for (int i : key_.things)
            if (i >= 0 && i < int(ed.doodads().size())) ids.insert(ed.doodads()[size_t(i)].id), first = first < 0 ? i : first;
        if (first < 0) return void(kind_ = Kind::None);
        const Doodad& d = ed.doodads()[size_t(first)];
        const DoodadType* t = ed.doodadTypes().find(d.id);
        const std::wstring name = (t && t->groupString ? widen(ed.unitTypes().statText(t->groupString - 1u)) + L"  " : std::wstring()) + L"#" + std::to_wstring(d.id);
        picture_ = {int(d.id), 0};
        const bool single = key_.things.size() == 1;
        headline_ = single ? name : std::to_wstring(key_.things.size()) + tr(L" doodads selected");
        if (!single) {
            subline_ = ids.size() == 1 ? name : std::to_wstring(ids.size()) + tr(L" doodad types");
            return stateRow(ed);
        }
        info(L"Position", std::to_wstring(d.x) + L", " + std::to_wstring(d.y));
        if (t) info(L"Size", std::to_wstring(t->width) + L" x " + std::to_wstring(t->height) + tr(L" tiles"));
        stateRow(ed);
    }
    // Disabled, for the selected doors and traps.
    void stateRow(const Editor& ed) {
        size_t have = 0, off = 0;
        for (int i : key_.things) have += ed.doodadHasState(i), off += ed.doodadDisabled(i);
        if (!have) return;
        int type = -1;  // (the first one's door or trap)
        for (int i : key_.things)
            if (ed.doodadHasState(i) && type < 0) type = ed.doodadTypes().find(ed.doodads()[size_t(i)].id)->overlaySprite;
        disabled_.setTip(spriteDisabledTip(type));
        disabled_.setOn(off == have), disabled_.setEnabled(!key_.held);
        row(L"", disabled_);
    }

    void showTerrain(const Editor&) {
        kind_ = Kind::Terrain;
        const Rect& r = key_.box;
        const int w = int(r.right - r.left) / 32, h = int(r.bottom - r.top) / 32;
        headline_ = std::to_wstring(w) + L" x " + std::to_wstring(h) + tr(L" tiles selected");
        info(L"Position", std::to_wstring(r.left / 32) + L", " + std::to_wstring(r.top / 32));
        info(L"Tiles", std::to_wstring(key_.things.front() > 0 ? key_.things.front() : w * h));
    }
    void info(const wchar_t* label, std::wstring text) {
        size_t k = 0;
        for (const Row& r : rows_) k += r.field == &info_[0] || r.field == &info_[1];
        if (k >= std::size(info_)) return;
        info_[k].setText(std::move(text));
        row(label, info_[k]);
    }

    // --- The changes ---------------------------------------------------------------------------------------------------

    void commit(stardraft::kit::TextField& f) {
        if (f.parent() != &form_ || f.readOnly()) return;
        const Row* r = nullptr;
        for (const Row& x : rows_)
            if (x.field == &f) r = &x;
        if (!r || f.text() == r->text || committing_) return;
        if (!canEdit() || (f.text().empty() && &f != &name_)) {  // (an empty number: as it was)
            f.setText(r->text);
            return;
        }
        committing_ = true;
        if (kind_ == Kind::Units) commitUnit(f);
        else if (kind_ == Kind::Sprites) commitSprite();
        else if (kind_ == Kind::Locations) commitLocation();
        committing_ = false;
        sync();
        // (a value past its limits, or one the map did not take: the field shows what the map has)
        for (const Row& x : rows_)
            if (x.field == &f) f.setText(x.text);
    }
    static uint32_t number(const stardraft::kit::TextField& f) { return uint32_t(std::wcstoul(f.text().c_str(), nullptr, 10)); }
    void commitUnit(const stardraft::kit::TextField& f) {
        Editor& ed = *editor();
        const uint32_t v = number(f);
        const uint8_t percent = uint8_t(std::min(v, 100u));
        const int n = ed.updateUnits(units_, [&](Unit& u) {
            if (&f == &hp_ && (u.validProps & UnitProp::HitPoints)) u.hitPoints = percent;
            if (&f == &shields_ && (u.validProps & UnitProp::Shields)) u.shields = percent;
            if (&f == &energy_ && (u.validProps & UnitProp::Energy)) u.energy = percent;
            if (&f == &resources_ && (u.validProps & UnitProp::Resources)) u.resources = v;
            if (&f == &hangar_ && (u.validProps & UnitProp::Hangar)) u.hangar = uint16_t(std::min(v, 65535u));
            if (&f == &x_) u.x = uint16_t(std::min<uint32_t>(v, uint32_t(ed.width()) * 32 - 1));
            if (&f == &y_) u.y = uint16_t(std::min<uint32_t>(v, uint32_t(ed.height()) * 32 - 1));
        });
        if (n) edited(unitsMessage());
    }
    void updateSprites(const std::function<void(MapSprite&)>& change) {
        Editor& ed = *editor();
        std::vector<std::pair<int, MapSprite>> changes;
        for (int i : sprites_) {
            MapSprite s = ed.sprites()[size_t(i)];
            change(s);
            changes.push_back({i, s});
        }
        if (ed.updateSprites(changes)) edited(sprites_.size() == 1 ? tr(L"Changed the sprite") : tr(L"Changed the selected sprites"));
    }
    void commitSprite() {
        updateSprites([&](MapSprite& s) {
            if (!x_.text().empty()) s.x = uint16_t(std::min(number(x_), 65535u));
            if (!y_.text().empty()) s.y = uint16_t(std::min(number(y_), 65535u));
        });
    }
    void commitLocation() {
        Editor& ed = *editor();
        Editor::LocationEdit e;
        e.name = narrow(name_.text());
        e.rect = ed.locationEdges(location_), e.excluded = ed.locationElevation(location_), e.asTyped = true;
        if (location_ != kAnywhereLocation)
            e.rect = Rect{int(number(edge_[0])), int(number(edge_[1])), int(number(edge_[2])), int(number(edge_[3]))};
        std::string error;
        if (ed.editLocation(location_, e, &error)) edited(tr(L"Changed the location"));
        else if (!error.empty()) setMessage(trMessage(error));
    }
    void setOwner(int p) {
        if (p < 0 || !canEdit()) return refresh();
        if (kind_ == Kind::Sprites) return updateSprites([&](MapSprite& s) { s.owner = uint8_t(p); });
        const int n = editor()->updateUnits(units_, [&](Unit& u) { u.owner = uint8_t(p), u.validProps = uint16_t(u.validProps | UnitProp::Owner); });
        if (n) edited(unitsMessage());
    }
    void setState(int b, bool on) {
        if (!canEdit()) return refresh();
        const uint16_t bit = uint16_t(1 << b);
        const bool mod = key_.mod;
        const int n = editor()->updateUnits(units_, [&](Unit& u) {
            if (mod && on) u.validState = uint16_t(u.validState | bit);
            if (!on) u.state = uint16_t(u.state & ~bit);
            else if (u.validState & bit) u.state = uint16_t(u.state | bit);
        });
        if (n) edited(unitsMessage());
        else refresh();
    }
    void setElevation(int k, bool on) {
        if (!canEdit()) return refresh();
        Editor& ed = *editor();
        const uint16_t was = ed.locationElevation(location_), bit = uint16_t(1 << k);
        if (ed.setLocationElevation(location_, uint16_t(on ? was & ~bit : was | bit))) edited(tr(L"Changed the location"));
    }
    void setDisabled(bool on) {
        if (!canEdit()) return refresh();
        if (kind_ == Kind::Doodads) {
            if (editor()->setDoodadsDisabled(key_.things, on)) edited(tr(L"Changed the doodad"));
            return;
        }
        updateSprites([&](MapSprite& s) { s.flags = uint16_t(on ? s.flags | SpriteFlag::Disabled : s.flags & ~SpriteFlag::Disabled); });
    }
    void linkUnits() {
        if (canEdit() && units_.size() == 2 && editor()->linkUnits(units_[0], units_[1])) edited(tr(L"Linked the selected units"));
    }
    void goToLinked() {
        Editor* ed = editor();
        const int other = ed && units_.size() == 1 ? ed->linkedUnit(units_[0]) : -1;
        if (other < 0 || !canEdit()) return;
        ed->clearSelection(), ed->select(other, false);
        unitsListCenter(other);
        edited({});
    }
    void refresh() { rebuild(true); }  // (the fields show what the map has again)

    // --- The picture ---------------------------------------------------------------------------------------------------

    int headerH() const { return kind_ == Kind::None ? 0 : scale(kPad + kIcon + kPad); }
    void place() {
        const bool edit = hasProperties();
        const int foot = edit ? scale(stardraft::kit::kButtonH + kPad) : 0, room = std::max(0, height() - foot);
        scroll_.setFrame({0, 0, width(), room});
        const int pad = scale(kPad), w = std::max(scale(60), scroll_.viewportWidth() > 0 ? scroll_.viewportWidth() : width());
        form_.setFrame({pad, headerH(), std::max(pad + 1, w - pad), headerH() + form_.contentHeight()});
        int h = headerH() + (rows_.empty() ? 0 : form_.contentHeight() + pad);
        if (kind_ == Kind::Map) {
            playersY_ = headerH();
            h = playersY_ + scale(kLineH) * int(1 + std::max<size_t>(1, map_.players.size()) + 3) + scale(16 + kPad);  // (kPad: the room over Edit properties)
        }
        body_.setSize(w, std::max(h, 1));
        // Edit properties is under the content, and stays at the panel's bottom when the content scrolls.
        const int top = std::min(std::max(h, 1), room);
        edit_.setVisible(edit);
        const bool element = kind_ == Kind::Elements;
        gElementsLook.setVisible(element && edit), triggers_.setVisible(element && edit);
        if (element && edit) {
            bool shown = false;
            std::set<std::string> clicks;
            const size_t n = elementUses(gElem.selected[0].name, gElem.selected[0].picture, shown, clicks).size();
            triggers_.setText(n ? tr(L"Triggers") + std::wstring(L" (") + std::to_wstring(n) + L")" : std::wstring(tr(L"Add triggers")));
        }
        edit_.setText(tr(element ? L"Open element" : L"Edit properties"));
        if (element && edit) {  // (its rows scroll between the head and the buttons)
            const int y = std::max(headerH() + 1, height() - foot), right = std::max(pad + 2, width() - pad), mid = (pad + right) / 2;
            scroll_.setFrame({0, 0, width(), headerH()});
            gElementsLook.setFrame({pad, headerH(), right, y - scale(4)});
            triggers_.setFrame({pad, y, mid - scale(3), y + scale(stardraft::kit::kButtonH)}), edit_.setFrame({mid + scale(3), y, right, y + scale(stardraft::kit::kButtonH)});
            return scroll_.refresh();
        }
        if (edit) scroll_.setFrame({0, 0, width(), top}), edit_.setFrame({pad, top, std::max(pad + 1, width() - pad), top + scale(stardraft::kit::kButtonH)});
        scroll_.refresh();
    }
    void paintBody(draw::Canvas& c) {
        c.fill({0, 0, body_.width(), body_.height()}, kBg);
        const int pad = scale(kPad), w = body_.width() - pad;
        if (kind_ == Kind::None) return;
        if (kind_ == Kind::Map) return paintMap(c);
        int left = pad;
        if (picture_.first >= 0 && paintPicture) {
            const draw::Rect box{pad, pad, pad + scale(kIcon), pad + scale(kIcon)};
            const Mode m = kind_ == Kind::Sprites ? Mode::Sprites : kind_ == Kind::Doodads ? Mode::Doodads : Mode::Units;
            c.roundBox(box, kCtl, draw::kNone, float(scale(4)));
            paintPicture(c, box, m, picture_.first, picture_.second);
            left = box.right + pad;
        }
        if (kind_ == Kind::Elements && hasProperties()) elementsPaintInspected(c, {pad, pad, pad + scale(kIcon), pad + scale(kIcon)}), left = pad + scale(kIcon) + pad;
        paintHead(c, left, w);
    }
    void paintHead(draw::Canvas& c, int left, int right) {
        const int pad = scale(kPad), mid = pad + scale(kIcon) / 2;
        const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
        const bool two = !subline_.empty();
        c.text({left, two ? pad : pad, right, two ? mid + scale(2) : pad + scale(kIcon)}, headline_, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        if (two) c.text({left, mid, right, pad + scale(kIcon)}, subline_, kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
    }
    void paintMap(draw::Canvas& c) {
        const int pad = scale(kPad), right = body_.width() - pad, lh = scale(kLineH);
        paintHead(c, pad, right);
        int y = playersY_;
        y = kitpaint::drawSectionHeader(c, pad, right, y, lh, tr(L"Players"));
        rowsY_ = y;
        if (map_.players.empty()) c.text({pad, y, right, y + lh}, tr(L"No units and no start locations"), kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis), y += lh;
        for (size_t k = 0; k < map_.players.size(); ++k) {
            const InspectorMap::Player& p = map_.players[k];
            if (int(k) == hot_) c.roundBox({pad - scale(4), y, right + scale(4), y + lh}, kRowHot, draw::kNone, float(scale(3)));
            const uint32_t rgb = playerRgba(p.player, 0) >> 8;
            const int s = scale(12), sy = y + (lh - s) / 2;
            c.roundBox({pad, sy, pad + s, sy + s}, draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)), draw::kNone, float(scale(2)));
            const std::wstring what = (p.start < 0 ? std::wstring(tr(L"No start location")) : std::wstring()) + (p.start < 0 && p.units ? L"  \x00b7  " : L"") +
                                      (p.units ? std::to_wstring(p.units) + tr(p.units == 1 ? L" unit" : L" units") : std::wstring());
            const int tw = std::min(c.measure(what), (right - pad) * 2 / 3);
            c.text({pad + s + scale(8), y, right - tw - scale(6), y + lh}, tr(L"Player ") + std::to_wstring(p.player + 1), kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            c.text({right - tw, y, right, y + lh}, what, kDim, draw::kRight | draw::kMiddle | draw::kEllipsis);
            y += lh;
        }
        y = kitpaint::drawSectionHeader(c, pad, right, y + scale(8), lh, tr(L"Resources"));
        const auto line = [&](const std::wstring& a, const std::wstring& b) {
            c.text({pad, y, right, y + lh}, a, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            c.text({pad, y, right, y + lh}, b, kDim, draw::kRight | draw::kMiddle);
            y += lh;
        };
        wchar_t buf[96];
        std::swprintf(buf, 96, tr(L"Mineral fields: %d"), map_.fields);
        line(buf, std::to_wstring(map_.minerals));
        std::swprintf(buf, 96, tr(L"Vespene geysers: %d"), map_.geysers);
        line(buf, std::to_wstring(map_.gas));
    }
    int playerAt(draw::Point p) const {
        if (kind_ != Kind::Map || p.y < rowsY_) return -1;
        const int k = (p.y - rowsY_) / std::max(1, scale(kLineH));
        return k < int(map_.players.size()) ? k : -1;
    }
    bool bodyMouse(const draw::MouseEvent& e) {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const int h = e.kind == draw::MouseKind::Leave ? -1 : playerAt(e.pt);
            if (h != hot_) hot_ = h, body_.invalidate();
            return kind_ == Kind::Map;
        }
        if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
        const int k = playerAt(e.pt);
        const Editor* ed = editor();
        if (k < 0 || !ed || ed != key_.ed || ed->revision() != key_.revision) return false;
        int unit = map_.players[size_t(k)].start;
        for (int i = 0; unit < 0 && i < int(ed->units().size()); ++i)
            if (ed->units()[size_t(i)].owner == map_.players[size_t(k)].player) unit = i;
        if (unit >= 0) unitsListCenter(unit), shellState().dirty = true, invalidateMapView();
        return true;
    }

    // (a Tab stop only when there is something to scroll: the map's lines have no control)
    struct Scroll final : stardraft::kit::ScrollView {
        bool focusable() const override { return maxOffsetY() > 0 && stardraft::kit::ScrollView::focusable(); }
    };
    Scroll scroll_;
    Body body_;
    stardraft::kit::Form form_;
    stardraft::kit::Dropdown owner_;
    stardraft::kit::TextField hp_, shields_, energy_, resources_, hangar_, x_, y_, name_, edge_[4];
    stardraft::kit::CheckBox state_[5], elev_[6], disabled_;
    stardraft::kit::Label info_[2];
    stardraft::kit::Button link_, jump_, type_, edit_, triggers_;

    Key key_;
    Kind kind_ = Kind::None;
    std::vector<Row> rows_;
    std::vector<const draw::View*> shown_;  // the rows' fields that the form has
    std::vector<int> units_, sprites_;
    int location_ = -1;
    Unit first_{};
    InspectorMap map_;
    std::wstring headline_, subline_;
    std::pair<int, int> picture_{-1, 0};  // the palette's value (-1: none) and the owner
    int hot_ = -1, playersY_ = 0, rowsY_ = 0;
    bool committing_ = false;
};
