// Tools > Decorate terrain > Options (roadmap R37; portable, core.inc): Decorate's doodad filter and placement in a kit
// Dialog (Host::runModal). The left column filters the doodads by the flags of their tiles (stardraft::DoodadFilter);
// the right column is the placement (stardraft::DecorateOptions). The host (sdl_map_dialogs.inc: showDecorateDialog)
// runs it; the command saves the options and decorates (decorateOptionsCommand, map_commands.inc).

// The dialog's results (what its buttons return).
constexpr int kDecorateOk = 1, kDecorateCancel = 2, kDecorateReset = 3;

// The layout in pixels at 100 %, from the window's client area: two columns of rows (a label and its field).
namespace decorateLayout {
constexpr int kPad = 16;                      // ui::kDialogPad
constexpr int kLabelW = 150, kFieldW = 190;   // a row's label and field
constexpr int kColW = kLabelW + kFieldW, kGap = 32;
constexpr int kContentW = 2 * kColW + kGap;
constexpr int kRowH = 24, kPitch = 32;        // ui::kFieldH, ui::kFormRowH
constexpr int kHeadY = kPad;                  // the columns' headings
constexpr int kRowsY = kHeadY + kPitch;       // the first row
constexpr int kRows = 7;                      // rows in the longest column (the doodads)
constexpr int kNoteY = kRowsY + kRows * kPitch + 4;  // the count of doodads
constexpr int kButtonsY = kNoteY + kPitch + 8;
constexpr int kButtonH = 28;
constexpr int kWindowH = kButtonsY + kButtonH + kPad;
}  // namespace decorateLayout

class DecorateView final : public draw::View {
public:
    // `base`: the doodads that the filter takes from (decorateBaseDoodads), for the count; null: no count.
    DecorateView(const DecorateSettings& s, const stardraft::DoodadTypes* types, const stardraft::Tileset* tileset,
                 std::vector<uint16_t> base)
        : types_(types), tileset_(tileset), base_(std::move(base)) {
        using stardraft::kit::LabelTone;
        head_[0].setText(tr(L"Doodads"));
        head_[1].setText(tr(L"Placement"));
        for (auto& h : head_) add(h, {0, 0, 0, 0});
        const wchar_t* names[kFields] = {L"Walking", L"Buildable", L"Blocks view", L"Provides cover", L"Overlay", L"Overlay is a unit",
                                         L"Largest size", L"Where", L"Edge distance", L"Spacing", L"Clear round starts",
                                         L"Clear round resources"};
        for (int k = 0; k < kFields; ++k) {
            labels_[k].setText(tr(names[k]));
            add(labels_[k], {0, 0, 0, 0});
            fields_[k].onChange = [this](int) { sync(); };
            add(fields_[k], {0, 0, 0, 0});
        }
        fields_[kWalk].setItems({{tr(L"Any")}, {tr(L"Walkable")}, {tr(L"Partly walkable")}, {tr(L"Not walkable")},
                                 {tr(L"Blocks walking (partly or not walkable)")}});
        const std::vector<stardraft::kit::DropdownItem> want = {{tr(L"Any")}, {tr(L"Only")}, {tr(L"Never")}};
        for (int k = kBuildable; k <= kOverlayUnit; ++k) fields_[k].setItems(want);
        std::vector<stardraft::kit::DropdownItem> sizes = {{tr(L"No limit")}};
        for (int n : kSizes) sizes.push_back({std::to_wstring(n) + L" x " + std::to_wstring(n) + tr(L" tiles")});
        fields_[kSize].setItems(std::move(sizes));
        fields_[kWhere].setItems({{tr(L"Anywhere")}, {tr(L"Near the edges of walkable ground")}, {tr(L"Away from the edges")},
                                  {tr(L"Only on unwalkable ground")}});
        auto tiles = [](int lo, int hi) {
            std::vector<stardraft::kit::DropdownItem> v;
            for (int n = lo; n <= hi; ++n) v.push_back({std::to_wstring(n) + (n == 1 ? tr(L" tile") : tr(L" tiles"))});
            return v;
        };
        fields_[kEdge].setItems(tiles(1, 6));
        fields_[kSpacing].setItems(tiles(2, 12));
        fields_[kStarts].setItems(tiles(0, 8));
        fields_[kResources].setItems(tiles(0, 8));
        fixedSeed_.setLabel(tr(L"Same seed each time"));
        fixedSeed_.setPlainLabel(true);
        fixedSeed_.onChange = [this](bool) { sync(); };
        add(fixedSeed_, {0, 0, 0, 0});
        add(seed_, {0, 0, 0, 0});
        count_.setTone(LabelTone::Dim);
        add(count_, {0, 0, 0, 0});
        set(s);
    }

    void setDialog(stardraft::kit::Dialog* d) { dlg_ = d; }

    // The fields from `s`.
    void set(const DecorateSettings& s) {
        const int walks[] = {7, 1, 2, 4, 6};
        int w = 0;
        for (int k = 0; k < 5; ++k)
            if (walks[k] == s.filter.walk) w = k;
        fields_[kWalk].setValue(w);
        fields_[kBuildable].setValue(int(s.filter.buildable));
        fields_[kBlocksView].setValue(int(s.filter.blocksView));
        fields_[kCover].setValue(int(s.filter.cover));
        fields_[kOverlay].setValue(int(s.filter.overlay));
        fields_[kOverlayUnit].setValue(int(s.filter.overlayUnit));
        int size = 0;
        for (int k = 0; k < int(std::size(kSizes)); ++k)
            if (kSizes[k] == s.filter.maxWidth) size = k + 1;
        fields_[kSize].setValue(size);
        fields_[kWhere].setValue(int(s.options.where));
        fields_[kEdge].setValue(std::clamp(s.options.edgeTiles, 1, 6) - 1);
        fields_[kSpacing].setValue(std::clamp(s.options.spacingTiles, 2, 12) - 2);
        fields_[kStarts].setValue(std::clamp(s.options.clearStarts, 0, 8));
        fields_[kResources].setValue(std::clamp(s.options.clearResources, 0, 8));
        fixedSeed_.setOn(s.fixedSeed);
        seed_.setText(std::to_wstring(s.options.seed));
        sync();
    }

    // The settings that the fields give.
    DecorateSettings get() const {
        DecorateSettings s;
        const uint8_t walks[] = {7, 1, 2, 4, 6};
        s.filter.walk = walks[std::clamp(fields_[kWalk].value(), 0, 4)];
        auto want = [this](int k) { return stardraft::TraitWant(std::clamp(fields_[k].value(), 0, 2)); };
        s.filter.buildable = want(kBuildable), s.filter.blocksView = want(kBlocksView), s.filter.cover = want(kCover);
        s.filter.overlay = want(kOverlay), s.filter.overlayUnit = want(kOverlayUnit);
        const int size = fields_[kSize].value();
        s.filter.maxWidth = s.filter.maxHeight = size > 0 && size <= int(std::size(kSizes)) ? kSizes[size - 1] : 0;
        s.options.where = stardraft::DecorateWhere(std::clamp(fields_[kWhere].value(), 0, 3));
        s.options.edgeTiles = fields_[kEdge].value() + 1;
        s.options.spacingTiles = fields_[kSpacing].value() + 2;
        s.options.clearStarts = fields_[kStarts].value();
        s.options.clearResources = fields_[kResources].value();
        s.fixedSeed = fixedSeed_.on();
        s.options.seed = 1;
        try {
            if (!seed_.text().empty()) s.options.seed = uint32_t(std::stoul(seed_.text()));
        } catch (...) {
        }
        return s;
    }
    // How many doodads pass the filter (-1: no count).
    int passing() const {
        if (!types_ || !tileset_) return -1;
        return int(stardraft::filterDoodads(*types_, *tileset_, base_, get().filter).size());
    }

private:
    enum Field { kWalk, kBuildable, kBlocksView, kCover, kOverlay, kOverlayUnit, kSize, kWhere, kEdge, kSpacing, kStarts, kResources, kFields };
    static constexpr int kSizes[] = {1, 2, 3, 4, 6, 8};
    static constexpr int kLeftFields = kWhere;  // the doodads' fields; the rest are the placement's

    // The edge distance is on for the placements by the edges; the seed's number while Same seed each time is on; the
    // count follows the filter, and Decorate is on while a doodad passes it.
    void sync() {
        const int where = fields_[kWhere].value();
        fields_[kEdge].setEnabled(where == int(stardraft::DecorateWhere::NearEdges) || where == int(stardraft::DecorateWhere::AwayFromEdges));
        seed_.setReadOnly(!fixedSeed_.on());
        const int n = passing();
        if (n >= 0) count_.setText(std::to_wstring(n) + tr(L" of ") + std::to_wstring(base_.size()) + tr(L" doodads pass the filter"));
        if (dlg_) dlg_->setEnabledFor(kDecorateOk, n != 0);
    }

    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kBg); }

    void resized() override {
        using namespace decorateLayout;
        auto put = [](draw::View& v, int x, int y, int w, int h) { v.setFrame({scale(x), scale(y), scale(x + w), scale(y + h)}); };
        put(head_[0], 0, kHeadY, kColW, kRowH);
        put(head_[1], kColW + kGap, kHeadY, kColW, kRowH);
        for (int k = 0; k < kFields; ++k) {
            const bool left = k < kLeftFields;
            const int x = left ? 0 : kColW + kGap, y = kRowsY + (left ? k : k - kLeftFields) * kPitch;
            put(labels_[k], x, y, kLabelW - 8, kRowH);
            put(fields_[k], x + kLabelW, y, kFieldW, kRowH);
        }
        const int seedY = kRowsY + (kFields - kLeftFields) * kPitch;
        put(fixedSeed_, kColW + kGap, seedY, kLabelW + 40, kRowH);
        put(seed_, kColW + kGap + kLabelW + 50, seedY, kFieldW - 50, kRowH);
        put(count_, 0, kNoteY, kContentW, kRowH);
    }

    const stardraft::DoodadTypes* types_ = nullptr;
    const stardraft::Tileset* tileset_ = nullptr;
    std::vector<uint16_t> base_;
    stardraft::kit::Dialog* dlg_ = nullptr;
    stardraft::kit::Label head_[2];
    stardraft::kit::Label labels_[kFields];
    stardraft::kit::Dropdown fields_[kFields];
    stardraft::kit::CheckBox fixedSeed_;
    stardraft::kit::TextField seed_;
    stardraft::kit::Label count_;
};

// The dialog around `view`: its buttons (Decorate, Cancel, and Reset at the left: the default options) and the insets.
// Returns the window's size (the snapshots show it without a window).
inline draw::Point decorateDialogSetup(stardraft::kit::Dialog& dlg, DecorateView& view) {
    using namespace decorateLayout;
    dlg.setContent(view);
    std::vector<stardraft::kit::DialogButton> buttons;
    buttons.push_back({tr(L"Reset"), kDecorateReset, false, false, true, 0, true});
    buttons.push_back({tr(L"Decorate"), kDecorateOk, true, false, false, 0});
    buttons.push_back({tr(L"Cancel"), kDecorateCancel, false, true, false, 0});
    dlg.setButtons(std::move(buttons));
    dlg.stepped = [&view](int r) {
        if (r == kDecorateReset) view.set(DecorateSettings{});
    };
    dlg.setAllow([&view](int r) { return r != kDecorateOk || view.passing() != 0; });
    view.setDialog(&dlg);
    dlg.setInsets({kPad, 0, kPad, kPad, -(kButtonH + kPad), 8});
    return draw::Point{scale(kContentW + 2 * kPad), scale(kWindowH)};
}

// Runs Tools > Decorate terrain > Options from `from` (the program's anchor view). Decorate puts the fields into `s`;
// Cancel and the window's close box leave it as it was. Returns true when Decorate was pressed.
inline bool runDecorateDialog(draw::View& from, DecorateSettings& s, const stardraft::DoodadTypes* types,
                              const stardraft::Tileset* tileset, std::vector<uint16_t> base) {
    DecorateView view(s, types, tileset, std::move(base));
    stardraft::kit::Dialog dlg;
    const draw::Point size = decorateDialogSetup(dlg, view);
    const int r = dlg.run(from, tr(L"Decorate terrain"), size);
    if (r != kDecorateOk) return false;
    s = view.get();
    return true;
}
