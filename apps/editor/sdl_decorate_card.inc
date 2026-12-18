// The Decorate card (Tools > Decorate terrain > Options, the map's menu: Decorate...; OBJ-106): a floating card over the
// map (sdl_floating_card.inc) with Decorate's options (core/views_decorate.inc). While Preview is on, the doodads that
// Decorate would place are on the map: each change takes the last preview back (one undo step) and decorates again,
// a short time after the last change. The area is the terrain selection, else the whole map, and follows it while the
// card is open. Decorate keeps the preview (or decorates, with Preview off) and closes the card; the close button and
// Esc take the preview back. The options are saved when the card closes.
namespace {
DecoratePanel gDecoratePanel;
struct DecoratePreview {
    Editor* ed = nullptr;      // the map the card is for (another tab's map, or the map closed: the card closes)
    uint64_t openMark = 0;     // (its openMark: another map opened into the same editor)
    bool on = false;           // a preview is on the map
    uint64_t revision = 0;     // the map's state (stateId) after it, and its undo steps: another change since keeps it
    size_t steps = 0;
    int placed = 0;
    uint32_t seed = 1;         // the seed while Same seed each time is off (New layout: another)
    bool pending = false;      // a change waits for the preview
    uint64_t changedAt = 0;    // SDL_GetTicks of the last change
    Rect area{};               // the area of the last preview
    bool hadSel = false;
};
DecoratePreview gDecoratePreview;
bool gDecorateCardOpen = false;

uint32_t decorateRandomSeed() { return uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0x7fffffff) | 1u; }
// Whether `ed` is still a map of the program: the active one, or another tab's.
bool decorateEditorAlive(const Editor* ed) {
    if (!ed) return false;
    if (gState.ed.get() == ed) return true;
    for (const Doc& d : gDocs)
        if (d.ed.get() == ed) return true;
    return false;
}
// The preview on the map goes (undo, with no redo step: as if it was never there), when nothing changed the map since.
void decorateTakeBack() {
    DecoratePreview& p = gDecoratePreview;
    Editor* ed = p.ed;
    if (p.on && decorateEditorAlive(ed) && ed->isOpen() && ed->openMark() == p.openMark && ed->stateId() == p.revision &&
        ed->undoSteps() == p.steps) {
        ed->undoWithoutRedo();
        gState.dirty = true;
    }
    p.on = false, p.placed = 0;
}
// The seed that the card's options give.
uint32_t decorateSeedOf(const DecorateSettings& s) { return s.fixedSeed ? s.options.seed : gDecoratePreview.seed; }
void decorateShowStatus() {
    const DecorateSettings s = gDecoratePanel.get();
    const bool sel = gState.hasTerrainSel;
    wchar_t buf[128];
    std::swprintf(buf, 128, sel ? tr(L"%d doodads in the selection") : tr(L"%d doodads on the map"), gDecoratePreview.placed);
    if (gDecoratePanel.usedCount() == 0) gDecoratePanel.setStatus(tr(L"Check a doodad to use"));
    else if (!s.preview) gDecoratePanel.setStatus(sel ? tr(L"Decorate fills the selection") : tr(L"Decorate fills the map"));
    else gDecoratePanel.setStatus(buf);
}
// The preview again with the card's options.
void decorateRunPreview() {
    DecoratePreview& p = gDecoratePreview;
    p.pending = false;
    decorateTakeBack();
    Editor* ed = gState.ed.get() == p.ed ? p.ed : nullptr;
    const DecorateSettings s = gDecoratePanel.get();
    p.area = ed ? decorateArea(*ed) : Rect{}, p.hadSel = gState.hasTerrainSel;
    if (ed && ed->isOpen() && s.preview) {
        const std::vector<uint16_t> ids = decorateIds(*ed, gDecoratePanel.base(), s);
        DecorateOptions o = s.options;
        o.seed = decorateSeedOf(s);
        const int n = ids.empty() ? 0 : ed->decorate(ids, p.area, o);
        if (n > 0) p.on = true, p.placed = n, p.revision = ed->stateId(), p.steps = ed->undoSteps();
        gState.dirty = true;
        if (gNoBoxes) std::printf("decorate: preview %d (map has %zu doodads)\n", n, ed->doodads().size());
    }
    decorateShowStatus();
}
void decorateCardClosed() {
    decorateTakeBack();
    gDecoratePreview.pending = false;
    gDecorateCardOpen = false;
    decorateSettingsSave(gDecoratePanel.get());
    gDecoratePanel.set(gDecoratePanel.get(), nullptr, {});  // (no map behind the panel while it is closed)
    gDecoratePreview.ed = nullptr;
    gState.dirty = true;
    if (gNoBoxes && gState.ed) std::printf("decorate: closed (map has %zu doodads, %zu redo steps)\n", gState.ed->doodads().size(), gState.ed->redoSteps());
}
}  // namespace

FloatingCard gDecorateCard{L"Decorate terrain", gDecoratePanel, [] { decorateCardClosed(); }};

// Decorate: the preview stays (or Decorate places the doodads now) and the card closes.
void decorateCardApply() {
    Editor* ed = gState.ed.get() == gDecoratePreview.ed ? gDecoratePreview.ed : nullptr;
    DecoratePreview& p = gDecoratePreview;
    const DecorateSettings s = gDecoratePanel.get();
    if (p.pending || !p.on || !s.preview) decorateRunPreview();  // (the last change, or Preview off: decorate now)
    if (!s.preview && ed && ed->isOpen()) {                     // (Preview off: decorateRunPreview placed nothing)
        const std::vector<uint16_t> ids = decorateIds(*ed, gDecoratePanel.base(), s);
        DecorateOptions o = s.options;
        o.seed = decorateSeedOf(s);
        p.placed = ids.empty() ? 0 : ed->decorate(ids, decorateArea(*ed), o);
        p.on = p.placed > 0;
    }
    const int n = p.on ? p.placed : 0;
    p.on = false;  // (kept: closing takes nothing back)
    decorateSettingsSave(s);
    gDecorateCard.hide();
    gDecorateCardOpen = false;
    gState.dirty = true;
    setMessage(n ? L"Placed " + std::to_wstring(n) + L" doodads where they fit the terrain" : std::wstring(tr(L"No doodad fits the terrain there")));
    if (gNoBoxes) std::printf("decorate: placed %d\n", n);
}

void showDecorateCard() {
    Editor* ed = gState.ed.get();
    if (!ed || !ed->isOpen()) return;
    if (gDecorateCardOpen) return;  // (open: it stays)
    static bool wired = false;
    if (!wired) {
        wired = true;
        gDecoratePanel.onChange = [] {
            gDecoratePreview.pending = true;
            gDecoratePreview.changedAt = SDL_GetTicks();
            gState.dirty = true;
        };
        gDecoratePanel.onDecorate = [] { decorateCardApply(); };
        gDecoratePanel.onEscape = [] {
            gDecorateCard.hide();
            decorateCardClosed();
        };
        gDecoratePanel.onNewLayout = [] {
            gDecoratePreview.seed = decorateRandomSeed();
            if (gDecoratePanel.get().fixedSeed) gDecoratePanel.setSeed(gDecoratePreview.seed);
            gDecoratePreview.pending = true, gDecoratePreview.changedAt = 0;
            gState.dirty = true;
        };
    }
    draw::Bitmap* paletteBitmap(Mode what, int value, int owner, bool iconFrame, bool sprite);  // (sdl_pictures.inc)
    gDecoratePanel.pictureOf = [](uint16_t v) { return paletteBitmap(Mode::Doodads, v, 0, false, false); };
    gDecoratePanel.set(decorateSettings(), ed, decorateBaseDoodads());
    gDecoratePreview = DecoratePreview{};
    gDecoratePreview.ed = ed, gDecoratePreview.openMark = ed->openMark();
    gDecoratePreview.seed = decorateRandomSeed();
    gDecoratePreview.pending = true;
    gDecorateCardOpen = true;
    gDecorateCard.show(DecoratePanel::preferredSize());
    if (shellViewShown()) shellRelayout();
    if (gNoBoxes) std::printf("decorate: opened (map has %zu doodads)\n", ed->doodads().size());
    gState.dirty = true;
}

// Each frame: the card follows the map (closed with it), the selection and the palette's pick; the preview runs
// 150 ms after the last change (a slider's drag: once it rests).
void decorateCardFrame() {
    if (!gDecorateCardOpen) return;
    DecoratePreview& p = gDecoratePreview;
    Editor* ed = gState.ed.get();
    // (another tab's map, another map in this editor, or no map: the card closes; its preview goes from its own map)
    if (!ed || !ed->isOpen() || ed != p.ed || ed->openMark() != p.openMark) {
        gDecorateCard.hide();
        decorateCardClosed();
        return;
    }
    if (gDecoratePanel.setBase(decorateBaseDoodads())) p.pending = true, p.changedAt = SDL_GetTicks();  // (the palette's pick)
    gDecoratePanel.pollPictures();
    const Rect area = decorateArea(*ed);
    if (!p.pending && (area.left != p.area.left || area.top != p.area.top || area.right != p.area.right || area.bottom != p.area.bottom ||
                       gState.hasTerrainSel != p.hadSel))
        p.pending = true, p.changedAt = SDL_GetTicks();
    if (p.on && (ed->stateId() != p.revision || ed->undoSteps() != p.steps)) p.on = false;  // (the map changed: the preview stays as it is)
    if (p.pending && (gNoBoxes || SDL_GetTicks() - p.changedAt >= 150)) decorateRunPreview();  // (tests: at once)
    else if (p.pending) gState.dirty = true;  // (the next frame looks again)
}
// The snapshot harness's --dialog decorate-card: the card's content alone.
bool decorateCardShown() { return gDecorateCardOpen; }
int decorateCardPlaced() { return gDecoratePreview.on ? gDecoratePreview.placed : 0; }
DecoratePanel& decoratePanel() { return gDecoratePanel; }
