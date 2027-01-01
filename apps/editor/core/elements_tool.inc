// Elements mode of the map (docs/spec/triggers.md, TRG-346 on; docs/dev/elements-plan.md, section 9): the elements of the
// Elements workspace (texts, buttons, icons, boxes, pictures and effects), put on the map and changed there. An element with
// a place shows at it in the game: from map start, or when a trigger shows it at its place. The map draws each one as the
// game does, one map pixel for each sprite.
// Elements are in the trigger set (gTE.set), so the undo steps of this mode are the Triggers workspace's. A picture's file and
// size are in the project's lists (media_model.inc): gElem.media knows which of its steps this mode made.

struct ElementRef {
    bool picture = false;
    std::string name;
    bool operator==(const ElementRef&) const = default;
};
enum class ElementsHeld { None, Move, Size, Box, New };
enum class ElementsPreview { Edit, Start, Off, Over };
struct ElementsState {
    std::vector<ElementRef> selected;
    int part = -1;  // the action of the one selected drawing that is selected (-1: the whole drawing)
    ElementsPreview preview = ElementsPreview::Edit;
    ElementsHeld held = ElementsHeld::None;
    float fromX = 0, fromY = 0, toX = 0, toY = 0;
    bool moved = false;
    std::string into;       // a tool: the drawing that gets the new part (empty: a new element)
    int ready = 0;          // the Menu tool: which ready-made element it puts on the map (kReadyElements)
    bool again = false;     // the click is on an element that was selected before: it selects the part there
    bool fresh = false;     // the element is new: Enter in its name goes on to its text
    std::optional<ElementRef> hover;  // what is under the mouse, and its part
    int hoverPart = -1;
    struct Guide { bool down; int at, from, to; };
    std::vector<Guide> guides;  // a drag: the lines of other elements or parts that it is on, in map pixels
    int corner = 0;
    float screenX = 0, screenY = 0;  // where the player's screen is on the map now (elementsScreen)
    std::vector<ElementRef> before;       // (a box: what was selected)
    std::map<std::string, TriggerNode> nodes;                // (a drag: the drawings and effects as they were)
    std::map<std::string, ElementPlace> places;  // ... and the pictures' places
    draw::Rect sizeBox;                          // (Size: what it was, in map pixels)
    int pictureSize = 0;                         // (Size of a picture: the size so far, 0 none)
    bool pending = false;                        // a typed change that is not an undo step yet
    int typed = 0;                               // (counts the typed changes: the last one's timer makes the step)
    std::pair<int, int> pictureAt{-1, -1};       // where the picture files that are picked now go
    struct MediaStep { size_t at, steps; };
    std::vector<MediaStep> media, mediaRedo;     // (at: the triggers' step that it came after; steps: the lists' steps with it)
    const EudProject* project = nullptr;
};
ElementsState gElem;
struct ElementsClip {
    TriggerNode node;
    std::string base;
};
std::vector<ElementsClip> gElementsClip;

// What the mode asks of the program.
struct ElementsHost {
    std::function<void()> addPictureFiles;
    std::function<void(const std::string& name, const std::string& file)> open;  // in the Elements workspace (file: a picture's)
    std::function<bool(std::vector<ListPickItem>, const std::string& now, draw::Point at, std::string& out)> pickIcon, pickLocation;
    std::function<void(draw::View& from, draw::Point at, std::vector<kit::MenuItem>)> showMenu;
};
ElementsHost gElementsHost;
void elementsPanelSync();  // (below: ElementsPanelView)
void elementsFocusName();
void elementsFocusText();
bool prompt(const wchar_t* title, std::wstring& text);
bool shellAfter(int ms, std::function<void()> fn);

bool elementsModeShown() { return activeProject() != nullptr; }
bool elementsModeOffered() { return !activeProject() && !activeGameMod() && classicMode() && appState().ed && appState().ed->isOpen(); }
bool elementsToolOn() {
    const AppState& app = appState();
    return app.mode == Mode::Elements && elementsModeShown() && app.ed && app.ed->isOpen();
}
bool elementsSteps() { return gWorkspace == Workspace::Map && elementsToolOn(); }

// The open project's set is read, and the selection names elements that are there. False: no project.
bool elementsSync() {
    const EudProject* pr = activeProject();
    if (!pr) return false;
    if (gTE.project != pr && trigLoadSet()) trigRefreshTree({1});
    if (gElem.project != pr) {
        gElem = ElementsState{};
        gElem.project = pr;
    }
    return gTE.project == pr && !gTE.set.roots.empty();
}
const stardraft::ProjectPicture* elementsPicture(const std::string& name) {
    for (const auto& p : projectMedia().pictures)
        if (p.name == name) return &p;
    return nullptr;
}
bool elementsThere(const ElementRef& r) { return r.picture ? elementsPicture(r.name) != nullptr : elementNamed(r.name).node != nullptr; }
// The player's screen on the map, in map pixels: elements that are fixed to it show in it here. It stays in the middle of the view while
// the map scrolls. When it is larger than the view, the view goes over it, and takes it along at its edges.
draw::Rect elementsScreen() {
    const AppState& app = appState();
    int w = 0, h = 0;
    viewSize(w, h);
    const float gw = gameViewW(app), gh = gameViewH();
    if (w > 0 && h > 0 && app.zoom > 0) {
        const float edge = float(scale(16)) / app.zoom;
        const auto axis = [&](float& at, float from, float view, float size) {
            at = size + 2 * edge <= view ? from + (view - size) / 2 : std::clamp(at, from + view - size - edge, from + edge);
        };
        axis(gElem.screenX, app.camX, float(w) / app.zoom, gw), axis(gElem.screenY, app.camY, float(h) / app.zoom, gh);
    }
    const int x = int(std::lround(gElem.screenX)), y = int(std::lround(gElem.screenY));
    return {x, y, x + int(gw), y + int(gh)};
}
// A place as the map shows it now.
ElementPlace elementsOnMap(ElementPlace p) {
    if (p.on && p.screen) {
        const draw::Rect s = elementsScreen();
        p.x += s.left, p.y += s.top;
    }
    return p;
}
bool elementsFixed(const ElementRef& r) {  // (to the player's screen)
    const TriggerNode* n = r.picture ? nullptr : elementNamed(r.name).node;
    return n && n->variable.place.on && n->variable.place.screen;
}
draw::Rect elementsBox(const ElementRef& r);
// (The place on the map, also of an element that is fixed to the screen: as it shows now.)
ElementPlace elementsPlace(const ElementRef& r) {
    if (r.picture) {
        const auto it = gTE.set.picturePlaces.find(r.name);
        return it == gTE.set.picturePlaces.end() ? ElementPlace{} : it->second;
    }
    const TriggerNode* n = elementNamed(r.name).node;
    return n ? elementsOnMap(n->variable.place) : ElementPlace{};
}
void elementsSetPlace(const ElementRef& r, ElementPlace p) {
    const Editor& ed = *appState().ed;
    if (TriggerNode* n = r.picture || !p.on || !p.screen ? nullptr : elementNamed(r.name).node) {  // (all of it stays on the screen)
        const draw::Rect s = elementsScreen(), b = elementsBox(r);
        p.x = std::clamp(p.x - s.left, 0, std::max(0, s.width() - b.width())), p.y = std::clamp(p.y - s.top, 0, std::max(0, s.height() - b.height()));
        n->variable.place = p;
        return;
    }
    p.x = std::clamp(p.x, 0, ed.width() * 32 - 1), p.y = std::clamp(p.y, 0, ed.height() * 32 - 1);
    if (r.picture) {
        if (p.on) gTE.set.picturePlaces[r.name] = p;
        else gTE.set.picturePlaces.erase(r.name);
    } else if (TriggerNode* n = elementNamed(r.name).node) n->variable.place = p.on ? p : ElementPlace{};
}
bool elementsSelected(const ElementRef& r) { return std::find(gElem.selected.begin(), gElem.selected.end(), r) != gElem.selected.end(); }
// The one selected drawing; null: none, or more elements.
TriggerNode* elementsDrawing() {
    if (gElem.selected.size() != 1 || gElem.selected[0].picture) return nullptr;
    TriggerNode* n = elementNamed(gElem.selected[0].name).node;
    return n && n->isDrawing() ? n : nullptr;
}
// The part whose values the panel shows: the selected one, or the only one of the drawing. -1: none.
int elementsPart(const TriggerNode& n) {
    if (gElem.part >= 0 && gElem.part < int(n.actions.size())) return gElem.part;
    return n.actions.size() == 1 ? 0 : -1;
}
bool elementsLocked() {
    if (!collabTriggersLocked()) return false;
    setMessage(collabTriggersNotice());
    return true;
}
// An edit is done: it is an undo step, and it is saved.
void elementsStore(const std::wstring& message = {}) {
    gElem.pending = false, gElem.mediaRedo.clear();
    trigSave();
    trigRefreshTree(gTE.sel);
    if (!message.empty()) setMessage(message);
    appState().dirty = true;
    elementsPanelSync();
    shellMenusChanged();
}
void elementsFlush() {
    if (gElem.pending) elementsStore();
}
// After a typed letter: the map shows it at once, and a pause makes the undo step.
void elementsTyped() {
    gElem.pending = true, appState().dirty = true;
    gTrigDrawings = trigDrawings(gTE.set, gTE.project);
    shellAfter(900, [now = ++gElem.typed] { if (now == gElem.typed) elementsFlush(); });
}
// The set, the selection or the pictures changed elsewhere (an undo step, another workspace).
void elementsChanged() {
    gElem.pending = false;
    std::erase_if(gElem.selected, [](const ElementRef& r) { return !elementsThere(r); });
    if (const TriggerNode* n = elementsDrawing(); !n || gElem.part >= int(n->actions.size())) gElem.part = -1;
    appState().dirty = true;
    elementsPanelSync();
}
void elementsSelect(std::vector<ElementRef> to, int part = -1) {
    elementsFlush();
    gElem.selected = std::move(to), gElem.part = part, gElem.fresh = false;
    appState().dirty = true;
    elementsPanelSync();
    shellMenusChanged();
}
std::wstring elementsSaid(const wchar_t* one, const wchar_t* many, size_t n) { return n == 1 ? std::wstring(tr(one)) : numbersIn(many, {int(n)}); }

// --- Values of a part ------------------------------------------------------------------------------------------------------
std::string* elementsArg(TriggerCall& c, const char* name) {
    const TriggerDef* d = TriggerDef::find(c.def);
    const int i = d ? d->param(name) : -1;
    return i >= 0 && i < int(c.args.size()) ? &c.args[size_t(i)] : nullptr;
}
// A number that is typed as one (false: a variable or a sum, which only the game knows).
bool elementsNumber(TriggerCall& c, const char* name, int& out) {
    const std::string* a = elementsArg(c, name);
    if (!a || a->empty() || a->find_first_not_of("-0123456789") != std::string::npos) return false;
    out = std::atoi(a->c_str());
    return true;
}
void elementsSetNumber(TriggerCall& c, const char* name, int v) {
    if (std::string* a = elementsArg(c, name)) *a = std::to_string(v);
}
// A drawing starts at 0, 0: parts that are left of it or above it move the drawing's place.
void elementsTidyParts(TriggerNode& n) {
    for (const auto& [axis, at] : {std::pair{"x", &n.variable.place.x}, std::pair{"y", &n.variable.place.y}}) {
        int least = 0;
        for (TriggerCall& c : n.actions)
            if (int v = 0; elementsNumber(c, axis, v)) least = std::min(least, v);
        if (!least) continue;
        *at = std::max(0, *at + least);
        for (TriggerCall& c : n.actions)
            if (int v = 0; elementsNumber(c, axis, v)) elementsSetNumber(c, axis, v - least);
    }
}

// --- The pictures of the elements --------------------------------------------------------------------------------------------
struct ElementArt {
    std::string of;
    draw::Bitmap bitmap, smaller;
    std::string smallerOf;  // (elementsSmaller)
    int w = 0, h = 0;    // in map pixels
    int dx = 0, dy = 0;  // from the element's place to its upper left corner
    bool any = false;
};
// `art` at a size that is smaller than its pixels: each dot is the mean of the pixels that it covers, so that a line of one
// pixel stays at each zoom.
draw::Bitmap& elementsSmaller(ElementArt& a, int w, int h) {
    draw::Bitmap &b = a.smaller, &of = a.bitmap;
    if (b.width() == w && b.height() == h && a.smallerOf == a.of) return b;
    a.smallerOf = a.of;
    b.resize(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int x0 = x * of.width() / w, x1 = std::max(x0 + 1, (x + 1) * of.width() / w), y0 = y * of.height() / h, y1 = std::max(y0 + 1, (y + 1) * of.height() / h);
            uint32_t sum[4] = {}, n = uint32_t((x1 - x0) * (y1 - y0));
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u)
                    for (int k = 0; k < 4; ++k) sum[k] += of.pixels()[size_t(v) * size_t(of.width()) + size_t(u)] >> (k * 8) & 255;
            b.pixels()[size_t(y) * size_t(w) + size_t(x)] = sum[3] / n << 24 | sum[2] / n << 16 | sum[1] / n << 8 | sum[0] / n;
        }
    b.changed();
    return b;
}
std::map<std::string, ElementArt> gElementsArt;
std::map<std::tuple<std::string, int>, ElementArt> gElementsFrames;  // the pictures' and effects' frames

void elementsToBitmap(ElementArt& a, int w, int h, const std::vector<uint8_t>& px) {
    a.any = w > 0 && h > 0 && !px.empty();
    a.bitmap.resize(std::max(1, w), std::max(1, h));
    uint32_t* to = a.bitmap.pixels();
    if (!a.any) *to = 0;
    for (size_t i = 0; a.any && i < size_t(w) * size_t(h); ++i) {
        const uint32_t al = px[i * 4 + 3];
        to[i] = al << 24 | (px[i * 4 + 2] * al / 255) << 16 | (px[i * 4 + 1] * al / 255) << 8 | px[i * 4] * al / 255;
    }
    a.bitmap.changed();
}
std::shared_ptr<const stardraft::DrawArt> elementsDrawArt() { return stardraft::drawArt(appState().ed->gameData()); }
// `over`: the part under the mouse.
ElementArt& elementsDrawingArt(const TriggerNode& n, int over) {
    const stardraft::DrawButtons look = gElem.preview == ElementsPreview::Off ? stardraft::DrawButtons::Off : gElem.preview == ElementsPreview::Over ? stardraft::DrawButtons::Over : stardraft::DrawButtons::On;
    const auto art = elementsDrawArt();
    std::string of = std::to_string(int(look)) + "," + std::to_string(over) + "," + std::to_string(uintptr_t(art.get()));
    for (const TriggerCall& c : n.actions) {
        of += c.enabled ? "\n" : "\n-", of += c.def;
        for (const std::string& a : c.args) of += '\t', of += a;
    }
    ElementArt& a = gElementsArt[n.name];
    if (a.of == of) return a;
    a.of = of;
    int pixels = 0;
    const auto px = stardraft::drawingRgba(n, art.get(), gTE.set.variables(), a.w, a.h, pixels, look, over);
    elementsToBitmap(a, a.w, a.h, px);
    return a;
}
int elementsGameFrame() { return int(dataTickMs() / 42); }
void elementsFramesTrim() {
    size_t pixels = 0;
    for (const auto& [key, a] : gElementsFrames) pixels += size_t(a.bitmap.width()) * size_t(a.bitmap.height()) + size_t(a.smaller.width()) * size_t(a.smaller.height());
    if (gElementsFrames.size() > 400 || pixels > (size_t(32) << 20)) gElementsFrames.clear();  // (128 MB)
}
// A picture at the time of now; null: its dots are not ready.
ElementArt* elementsPictureArt(const stardraft::ProjectPicture& p) {
    const PicturesModel& m = picturesModel();
    const stardraft::EffectPicture* d = pictureDots(p);
    if (!d) d = pictureLastDots(p.file);
    if (!d || d->empty() || !m.kit || !m.kit->loaded()) return nullptr;
    const int n = std::max(1, int(d->frames.size()) - (d->frames.size() > 1 ? 1 : 0)), frame = elementsGameFrame() / std::max(1, d->cycles) % n;
    const bool hd = widgetsHd();
    elementsFramesTrim();
    ElementArt& a = gElementsFrames[{"p" + p.file, frame}];
    const std::string of = std::to_string(hd) + "," + std::to_string(uintptr_t(d)) + "," + std::to_string(d->width) + "x" + std::to_string(d->height) + "," + std::to_string(d->dots.size());
    if (a.of == of) return &a;
    a.of = of;
    constexpr int kMargin = 8;
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    stardraft::drawEffectPicture(*m.kit, *d, frame, hd, kMargin, w, h, px);
    elementsToBitmap(a, w, h, px);
    a.w = d->width + 2 * kMargin, a.h = d->height + 2 * kMargin, a.dx = -a.w / 2, a.dy = -a.h / 2;
    return &a;
}
// How far an effect reaches from its place (half of its picture).
int elementsEffectReach(const TriggerNode& n) {
    int reach = 24;
    for (const auto& l : n.variable.layers) {
        const Grp* g = l.visible ? dataSprites().grp(l.image) : nullptr;
        if (!g) continue;
        const int art = std::max(g->width, g->height) / 2, way = std::max({std::abs(l.x), std::abs(l.y), std::abs(l.x + l.moveX), std::abs(l.y + l.moveY)});
        reach = std::max(reach, std::min(art, 96) + way + (l.pattern == stardraft::EffectPattern::None ? 0 : l.size));
    }
    return std::min(reach, 1024);
}
ElementArt* elementsEffectArt(const TriggerNode& n) {
    const auto& layers = n.variable.layers;
    const bool repeat = n.variable.effectRepeat;
    const int length = std::max(1, stardraft::effectLength(layers, {}, repeat));
    int64_t all = length;  // until each area's own cycle begins together with the effect again (TRG-264)
    for (const auto& l : layers)
        if (const int cycle = l.visible ? stardraft::effectCycle(l, repeat) : 0; cycle && std::lcm(all, int64_t(cycle)) <= 1 << 16) all = std::lcm(all, int64_t(cycle));
    const int since = int(elementsGameFrame() % all) / 2 * 2, time = since % length, reach = elementsEffectReach(n);
    if (layers.empty()) return nullptr;
    elementsFramesTrim();
    ElementArt& a = gElementsFrames[{"e" + n.name, since}];
    std::string of = std::to_string(widgetsHd()) + "," + std::to_string(dataState().edits) + "," + std::to_string(int(repeat));
    for (const auto& l : layers)
        for (int v : {l.image, l.first, l.last, l.step, int(l.look), l.x, l.y, l.moveX, l.moveY, l.start, l.length, int(l.visible), int(l.pattern), l.copies, l.size, l.angle, l.delay}) of += "," + std::to_string(v);
    if (a.of == of) return &a;
    a.of = of;
    // On black and on white: what is the same on both is the effect, the rest is the ground.
    const int k = widgetsHd() && reach <= 256 ? kHdScale : 1, side = reach * 2;  // (a large one: the SD images, to draw it in time)
    Sprite dark, light;
    for (Sprite* s : {&dark, &light}) {
        s->width = s->height = side * k, s->originX = s->originY = reach * k;
        s->rgba.assign(size_t(s->width) * size_t(s->height) * 4, s == &light ? 255 : 0);
        for (size_t i = 3; i < s->rgba.size(); i += 4) s->rgba[i] = 255;
        effectpage::drawLayers(*s, k, layers, time, repeat ? since : -1, effectpage::gOwner);
    }
    a.any = true, a.w = a.h = side, a.dx = a.dy = -reach;
    a.bitmap.resize(dark.width, dark.height);
    for (size_t i = 0; i < size_t(dark.width) * size_t(dark.height); ++i) {
        const uint8_t *b = &dark.rgba[i * 4], *w = &light.rgba[i * 4];
        const int most = std::max({int(b[0]), int(b[1]), int(b[2])}), al = std::clamp(255 - std::min({w[0] - b[0], w[1] - b[1], w[2] - b[2]}), most, 255);
        a.bitmap.pixels()[i] = uint32_t(al) << 24 | uint32_t(b[2]) << 16 | uint32_t(b[1]) << 8 | b[0];
    }
    a.bitmap.changed();
    return &a;
}

// --- Where they are -----------------------------------------------------------------------------------------------------------
// The elements on the map, the lowest first.
std::vector<ElementRef> elementsPlaced() {
    std::vector<ElementRef> out, drawings, fixed;
    for (const EffectAt& e : elementNodes(gTE.set))
        if (e.node->variable.place.on) (!e.node->isDrawing() ? out : e.node->variable.place.screen ? fixed : drawings).push_back({false, e.node->name});
    for (const auto& p : projectMedia().pictures)
        if (gTE.set.picturePlaces.count(p.name)) out.push_back({true, p.name});
    out.insert(out.end(), drawings.begin(), drawings.end()), out.insert(out.end(), fixed.begin(), fixed.end());
    return out;
}
// The part's box in map pixels.
draw::Rect elementsPartBox(const TriggerNode& n, int part) {
    const TriggerCall& c = n.actions[size_t(part)];
    const TriggerDef* d = stardraft::drawBlock(c.def) ? TriggerDef::find(c.def) : nullptr;
    if (!d) return {};
    const auto art = elementsDrawArt();
    const stardraft::DrawUse u = stardraft::drawUse(c, *d, art.get(), gTE.set.variables());
    const int w = std::max({u.picture.shape.width, u.boxWidth, 4}), h = std::max({u.picture.shape.height, u.boxHeight, 4});
    const ElementPlace at = elementsOnMap(n.variable.place);
    const int x = at.x + std::max(0, u.x), y = at.y + std::max(0, u.y);
    return {x, y, x + w + 2, y + h + 2};  // (with the outline)
}
draw::Rect elementsBox(const ElementRef& r) {
    const ElementPlace p = elementsPlace(r);
    if (r.picture) {
        const auto* pic = elementsPicture(r.name);
        const auto* d = pic ? pictureDots(*pic) : nullptr;
        if (pic && !d) d = pictureLastDots(pic->file);
        const int size = pic ? pic->settings.size : 32, longer = d ? std::max({1, d->width, d->height}) : 1;
        const int w = d ? std::max(8, d->width * size / longer) : size, h = d ? std::max(8, d->height * size / longer) : size;
        return {p.x - w / 2, p.y - h / 2, p.x - w / 2 + w, p.y - h / 2 + h};
    }
    const TriggerNode* n = elementNamed(r.name).node;
    if (!n) return {};
    if (!n->isDrawing()) {
        const int reach = std::min(elementsEffectReach(*n), 64);
        return {p.x - reach, p.y - reach, p.x + reach, p.y + reach};
    }
    draw::Rect all{p.x, p.y, p.x + 8, p.y + 8};
    for (int i = 0; i < int(n->actions.size()); ++i) {
        const draw::Rect b = elementsPartBox(*n, i);
        all.right = std::max(all.right, b.right), all.bottom = std::max(all.bottom, b.bottom);
    }
    return all;
}
int elementsPartAt(const TriggerNode& n, float x, float y) {
    for (int i = int(n.actions.size()) - 1; i >= 0; --i)
        if (elementsPartBox(n, i).contains({int(x), int(y)})) return i;
    return -1;
}
// The top element at the map point.
std::optional<ElementRef> elementsAt(float x, float y) {
    const auto all = elementsPlaced();
    const int reach = int(std::ceil(3 / std::max(0.05f, appState().zoom)));
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        draw::Rect b = elementsBox(*it);
        b.left -= reach, b.top -= reach, b.right += reach, b.bottom += reach;
        if (b.contains({int(std::floor(x)), int(std::floor(y))})) return *it;
    }
    return std::nullopt;
}

// --- The size ------------------------------------------------------------------------------------------------------------------
// What the corners of the selection size: a picture, or a text, a box or a button (the selected part, or the only one).
bool elementsSizable(draw::Rect& box) {
    if (gElem.preview != ElementsPreview::Edit || gElem.selected.size() != 1 || !elementsPlace(gElem.selected[0]).on) return false;
    if (gElem.selected[0].picture) return box = elementsBox(gElem.selected[0]), true;
    const TriggerNode* n = elementsDrawing();
    const int part = n ? elementsPart(*n) : -1;
    if (part < 0 || n->actions[size_t(part)].def == "act.drawicon") return false;
    box = elementsPartBox(*n, part);
    return true;
}
std::pair<int, int> elementsCorner(const draw::Rect& b, int k) { return {k == 1 || k == 2 ? b.right : b.left, k >= 2 ? b.bottom : b.top}; }
int elementsCornerAt(float x, float y) {
    draw::Rect b;
    if (!elementsSizable(b)) return -1;
    const float reach = float(scale(8)) / std::max(0.01f, appState().zoom);
    for (int k : {2, 1, 3, 0})
        if (const auto [cx, cy] = elementsCorner(b, k); std::abs(x - float(cx)) <= reach && std::abs(y - float(cy)) <= reach) return k;
    return -1;
}
// --- Lines to align to -----------------------------------------------------------------------------------------------------------
std::array<int, 3> elementsLines(const draw::Rect& b, bool down) { return down ? std::array{b.left, (b.left + b.right) / 2, b.right} : std::array{b.top, (b.top + b.bottom) / 2, b.bottom}; }
// What a drag aligns to: the other parts of the drawing, or the other elements on the map.
std::vector<draw::Rect> elementsBeside(bool parts) {
    std::vector<draw::Rect> out;
    if (const TriggerNode* n = elementsDrawing(); parts && n) {
        for (int i = 0; i < int(n->actions.size()); ++i)
            if (i != gElem.part) out.push_back(elementsPartBox(*n, i));
        return out;
    }
    const bool fixed = !gElem.selected.empty() && elementsFixed(gElem.selected[0]);
    for (const ElementRef& r : elementsPlaced())
        if (!elementsSelected(r) && elementsFixed(r) == fixed) out.push_back(elementsBox(r));
    if (fixed) out.push_back(elementsScreen());  // (the edges and the middle of the screen)
    return out;
}
int elementsSnapReach() { return std::max(1, int(std::lround(float(scale(5)) / std::max(0.05f, appState().zoom)))); }
// How far to the nearest line of `to` from one of `from`; 0: none is near.
int elementsSnap(const std::vector<int>& from, const std::vector<draw::Rect>& to, bool down) {
    int best = elementsSnapReach() + 1;
    for (const draw::Rect& o : to)
        for (const int line : elementsLines(o, down))
            for (const int f : from)
                if (std::abs(line - f) < std::abs(best)) best = line - f;
    return std::abs(best) > elementsSnapReach() ? 0 : best;
}
// The lines that `b` is on now.
void elementsGuides(const draw::Rect& b, const std::vector<draw::Rect>& to) {
    gElem.guides.clear();
    for (const bool down : {true, false})
        for (const int f : elementsLines(b, down)) {
            int from = INT_MAX, end = INT_MIN;
            for (const draw::Rect& o : to)
                for (const int line : elementsLines(o, down))
                    if (line == f) from = std::min({from, down ? o.top : o.left, down ? b.top : b.left}), end = std::max({end, down ? o.bottom : o.right, down ? b.bottom : b.right});
            if (from < end) gElem.guides.push_back({down, f, from, end});
        }
}
// The part that a drag moves, or all selected elements.
draw::Rect elementsHeldBox() {
    if (const TriggerNode* n = elementsDrawing(); n && gElem.part >= 0) return elementsPartBox(*n, gElem.part);
    draw::Rect all{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
    for (const ElementRef& r : gElem.selected)
        if (elementsPlace(r).on) {
            const draw::Rect b = elementsBox(r);
            all = {std::min(all.left, b.left), std::min(all.top, b.top), std::max(all.right, b.right), std::max(all.bottom, b.bottom)};
        }
    return all;
}
void elementsSizeTo(float x, float y, bool snaps) {
    gElem.guides.clear();
    std::vector<draw::Rect> beside;
    if (const TriggerNode* n = gElem.selected[0].picture ? nullptr : elementsDrawing(); n && snaps && n->actions[size_t(elementsPart(*n))].def != "act.drawtext") {
        beside = elementsBeside(n->actions.size() > 1);
        x = std::round(x), y = std::round(y);
        x += float(elementsSnap({int(x)}, beside, true)), y += float(elementsSnap({int(y)}, beside, false));
    }
    const ElementRef r = gElem.selected[0];
    const draw::Rect& b = gElem.sizeBox;
    const auto [ax, ay] = elementsCorner(b, (gElem.corner + 2) % 4);
    const int w = std::abs(int(std::lround(x)) - ax), h = std::abs(int(std::lround(y)) - ay);
    if (r.picture) {  // (from its middle: that is its place)
        const auto* p = elementsPicture(r.name);
        const ElementPlace at = elementsPlace(r);
        const float by = std::max(std::abs(x - float(at.x)) * 2 / float(std::max(1, b.width())), std::abs(y - float(at.y)) * 2 / float(std::max(1, b.height())));
        stardraft::EffectPictureSettings s = p->settings;
        s.size = int(std::lround(float(s.size) * by));
        stardraft::fixEffectPictureSettings(s);
        gElem.pictureSize = s.size;
        return;
    }
    TriggerNode* n = elementsDrawing();
    if (!n) return;
    const TriggerNode& was = gElem.nodes.at(r.name);
    *n = was;
    const int part = elementsPart(*n);
    TriggerCall& c = n->actions[size_t(part)];
    int nw = b.width(), nh = b.height();
    if (c.def == "act.drawtext") {
        static constexpr int sizes[] = {8, 10, 12, 14, 16};
        int now = 10;
        elementsNumber(c, "font", now);
        const float want = float(now) * float(h) / float(std::max(1, b.height()));
        int best = 8;
        for (int s : sizes)
            if (std::abs(float(s) - want) < std::abs(float(best) - want)) best = s;
        elementsSetNumber(c, "font", best);
        const draw::Rect to = elementsPartBox(*n, part);
        nw = to.width(), nh = to.height();
    } else {
        nw = std::clamp(w, 3, 202), nh = std::clamp(h, 3, 102);
        elementsSetNumber(c, "w", nw - 2), elementsSetNumber(c, "h", nh - 2);
    }
    // The corner across stays.
    const int dx = gElem.corner == 0 || gElem.corner == 3 ? b.width() - nw : 0, dy = gElem.corner < 2 ? b.height() - nh : 0;
    if (n->actions.size() == 1) n->variable.place.x = std::max(0, was.variable.place.x + dx), n->variable.place.y = std::max(0, was.variable.place.y + dy);
    else {
        int px = 0, py = 0;
        if (elementsNumber(c, "x", px)) elementsSetNumber(c, "x", px + dx);
        if (elementsNumber(c, "y", py)) elementsSetNumber(c, "y", py + dy);
        elementsTidyParts(*n);
    }
    if (!beside.empty()) elementsGuides(elementsPartBox(*n, part), beside);
}

// --- The mouse ------------------------------------------------------------------------------------------------------------------
TriggerCall elementsNewPart(int tool, int w, int h) {
    switch (tool) {
    case EButton: {
        TriggerCall c = elementPart("act.drawbutton", {{"name", "Button"}, {"text", "Button"}});
        if (w) elementsSetNumber(c, "w", std::clamp(w, 8, 200)), elementsSetNumber(c, "h", std::clamp(h, 8, 100));
        return c;
    }
    case EBox: {
        TriggerCall c = elementPart("act.drawbox", {});
        if (w) elementsSetNumber(c, "w", std::clamp(w, 1, 200)), elementsSetNumber(c, "h", std::clamp(h, 1, 100));
        return c;
    }
    case EIcon: return elementPart("act.drawicon", {{"icon", "237"}});
    default: return elementPart("act.drawtext", {{"name", "Label"}, {"text", "Text"}});
    }
}
void elementsToSelect() {
    AppState& app = appState();
    app.toolByMode[int(Mode::Elements)] = ESelect, gElem.ready = 0;
    shellToolsChanged();
    updateStatus();
}
// The drawing that gets a tool's part: the selected one with Shift, else the one that the point is in. Alt, or nothing there: a new element.
std::string elementsInto(int tool, float x, float y, unsigned mods) {
    if (tool == ESelect || tool == EPicture || tool == EMenu || (mods & draw::kAlt)) return {};
    const TriggerNode* now = elementsDrawing();
    if (now && !now->variable.place.on) now = nullptr;
    const draw::Point at{int(std::floor(x)), int(std::floor(y))};
    if (now && ((mods & draw::kShift) || elementsBox(gElem.selected[0]).contains(at))) return now->name;
    const auto all = elementsPlaced();
    for (auto it = all.rbegin(); it != all.rend(); ++it)
        if (const TriggerNode* n = it->picture ? nullptr : elementNamed(it->name).node; n && n->isDrawing() && elementsBox(*it).contains(at)) return n->name;
    return {};
}
void elementsNamePart(const TriggerNode& n, TriggerCall& part) {
    std::string* name = elementsArg(part, "name");
    if (!name) return;
    std::set<std::string> used;
    for (const TriggerCall& c : n.actions)
        if (const std::string* o = &c == &part ? nullptr : elementsArg(const_cast<TriggerCall&>(c), "name")) used.insert(*o);
    std::string base = *name;
    while (used.count(*name) && base.size() > 1 && base.back() >= '0' && base.back() <= '9') base.pop_back();
    while (base.size() > 1 && base.back() == ' ' && used.count(*name)) base.pop_back();
    for (int k = 2; used.count(*name); ++k) *name = base + " " + std::to_string(k);
}
// After a change of the part's text: a name that was made from the text before is made from the new one. The blocks that use the
// part follow, and the trigger of its click.
void elementsNameFollow(TriggerNode& n, int part, const std::string& was) {
    TriggerCall& c = n.actions[size_t(part)];
    std::string *name = elementsArg(c, "name"), *text = elementsArg(c, "text");
    if (!name || !text || !elementNameFollows(*name, was)) return;
    const std::string before = *name, to = elementNameOf(*text);
    if (to.empty() || to == before) return;
    *name = to, elementsNamePart(n, c);
    if (*name == before) return;
    const std::string now = *name, title = n.name + ": ";
    gTE.set.renamePart(n.name, before, now);
    const std::function<void(TriggerNode&)> walk = [&](TriggerNode& t) {
        for (TriggerNode& o : t.children)
            if (o.kind == TriggerNode::Kind::Trigger && o.name == title + before) o.name = trigUniqueName(t, title + now);
            else if (o.kind != TriggerNode::Kind::Trigger) walk(o);
    };
    for (TriggerNode& r : gTE.set.roots) walk(r);
}
void elementsReadable(const ElementRef& r);
void elementsPutReady(int which, int x, int y) {
    if (elementsLocked()) return;
    TriggerNode n = elementReady(which);
    n.variable.place = {true, std::max(0, x), std::max(0, y)};
    const std::string name = elementAdd(std::move(n), kReadyElements[which].name);
    if (name.empty()) return;
    elementsToSelect();
    gElem.selected = {{false, name}}, gElem.part = -1;
    ElementPlace p = elementNamed(name).node->variable.place;  // (menus, shops and titles are for the player's screen: all of it is in the frame)
    p.screen = true, elementsSetPlace(gElem.selected[0], p);
    elementsStore(mediaText(L"Added the element %s", widen(name)));
    elementsReadable(gElem.selected[0]);
    elementsFocusName();
}
// A new element, or a part of the drawing `into`, at the map point.
void elementsPut(int tool, int x, int y, int w, int h, const std::string& into) {
    if (tool == EMenu) return elementsPutReady(gElem.ready, x, y);
    if (elementsLocked()) return;
    TriggerCall part = elementsNewPart(tool, w, h);
    if (TriggerNode* to = into.empty() ? nullptr : elementNamed(into).node; to && to->isDrawing() && to->variable.place.on) {
        const ElementPlace at = elementsOnMap(to->variable.place);
        elementsSetNumber(part, "x", x - at.x), elementsSetNumber(part, "y", y - at.y);
        elementsNamePart(*to, part);
        to->actions.push_back(std::move(part));
        gElem.selected = {{false, into}};
        gElem.part = int(to->actions.size()) - 1;
        elementsTidyParts(*to);
        elementsToSelect();
        elementsStore(mediaText(L"Added the part to %s", widen(into)));
        if (tool == EText || tool == EButton) elementsFocusText();
        return;
    }
    static constexpr const char* names[] = {"", "Text", "Button", "Icon", "Box"};
    std::vector<TriggerCall> parts;
    parts.push_back(std::move(part));
    TriggerNode n = elementDrawing(names[tool], std::move(parts));
    n.variable.place = {true, std::max(0, x), std::max(0, y)};
    const std::string name = elementAdd(std::move(n), names[tool]);
    if (name.empty()) return;
    elementsToSelect();
    gElem.selected = {{false, name}}, gElem.part = -1;
    gElem.fresh = true;
    elementsStore(mediaText(L"Added the element %s", widen(name)));
    elementsReadable(gElem.selected[0]);
    elementsFocusName();
}
// A drag starts: the elements as they are now.
void elementsKeep() {
    gElem.nodes.clear(), gElem.places.clear();
    for (const ElementRef& r : gElem.selected)
        if (r.picture) gElem.places[r.name] = elementsPlace(r);
        else if (const TriggerNode* n = elementNamed(r.name).node) gElem.nodes[r.name] = *n;
}
void elementsPutBack() {
    for (const auto& [name, n] : gElem.nodes)
        if (TriggerNode* to = elementNamed(name).node) *to = n;
    for (const auto& [name, p] : gElem.places) elementsSetPlace({true, name}, p);
}
void elementsMoveBy(int dx, int dy) {
    if (TriggerNode* n = elementsDrawing(); n && gElem.part >= 0 && n->actions.size() > 1) {
        TriggerCall& c = n->actions[size_t(gElem.part)];
        int v = 0;
        if (elementsNumber(c, "x", v)) elementsSetNumber(c, "x", v + dx);
        if (elementsNumber(c, "y", v)) elementsSetNumber(c, "y", v + dy);
        return elementsTidyParts(*n);
    }
    for (const ElementRef& r : gElem.selected)
        if (ElementPlace p = elementsPlace(r); p.on) p.x += dx, p.y += dy, elementsSetPlace(r, p);
}
void elementsDown(float x, float y, unsigned mods) {
    AppState& app = appState();
    if (!elementsToolOn() || !elementsSync()) return;
    elementsFlush();
    const int tool = currentTool(app);
    const bool shift = (mods & draw::kShift) != 0;
    app.dirty = true;
    gElem.fromX = gElem.toX = x, gElem.fromY = gElem.toY = y, gElem.moved = gElem.again = false;
    gElem.guides.clear(), gElem.hover.reset();
    if (tool == EPicture) {
        if (elementsLocked()) return;
        gElem.pictureAt = {int(x), int(y)};
        if (gElementsHost.addPictureFiles) gElementsHost.addPictureFiles();
        return;
    }
    if (tool != ESelect) {
        gElem.held = ElementsHeld::New, gElem.into = elementsInto(tool, x, y, mods), app.drag = Drag::Elements;
        return;
    }
    if (const int k = elementsCornerAt(x, y); k >= 0) {
        if (elementsLocked()) return;
        elementsSizable(gElem.sizeBox);
        gElem.corner = k, gElem.pictureSize = 0, elementsKeep();
        gElem.held = ElementsHeld::Size, app.drag = Drag::Elements;
        return;
    }
    const auto hit = elementsAt(x, y);
    if (!hit) {
        gElem.before = shift ? gElem.selected : std::vector<ElementRef>{};
        elementsSelect(gElem.before);
        gElem.held = ElementsHeld::Box, app.drag = Drag::Elements;
        return;
    }
    std::vector<ElementRef> sel = gElem.selected;
    if (shift && elementsSelected(*hit)) return std::erase(sel, *hit), elementsSelect(sel);
    if (!elementsSelected(*hit)) {
        if (!shift) sel.clear();
        sel.push_back(*hit), elementsSelect(sel);
    } else if (const TriggerNode* n = elementsDrawing(); n && gElem.part >= 0) elementsSelect(sel, elementsPartAt(*n, x, y));  // (another part of the same menu)
    else gElem.again = !shift;
    elementsKeep();
    gElem.held = ElementsHeld::Move, app.drag = Drag::Elements;
}
void elementsMove(float x, float y, unsigned mods) {
    AppState& app = appState();
    if (!elementsToolOn()) return;
    if (gElem.preview != ElementsPreview::Edit) app.dirty = true;  // (the button under the mouse)
    if (gElem.held == ElementsHeld::None) {
        if (!elementsSync()) return;
        const int tool = currentTool(app);
        const auto hit = tool == ESelect ? elementsAt(x, y) : std::nullopt;
        const TriggerNode* n = hit && !hit->picture && elementsSelected(*hit) ? elementsDrawing() : nullptr;  // (a click there selects the part)
        const int part = n && n->actions.size() > 1 ? elementsPartAt(*n, x, y) : -1;
        const std::string into = elementsInto(tool, x, y, mods);
        if (hit != gElem.hover || part != gElem.hoverPart || into != gElem.into) app.dirty = true;
        if (tool != ESelect && tool != EPicture) app.dirty = true;  // (the new element follows the mouse)
        gElem.hover = hit, gElem.hoverPart = part, gElem.into = into;
        return;
    }
    app.dirty = true;
    gElem.toX = x, gElem.toY = y;
    if (std::hypot(x - gElem.fromX, y - gElem.fromY) * app.zoom > 3) gElem.moved = true;
    if (!gElem.moved) return;
    switch (gElem.held) {
    case ElementsHeld::Box: {
        const draw::Rect in{int(std::min(gElem.fromX, x)), int(std::min(gElem.fromY, y)), int(std::max(gElem.fromX, x)) + 1, int(std::max(gElem.fromY, y)) + 1};
        gElem.selected = gElem.before;
        for (const ElementRef& r : elementsPlaced())
            if (const draw::Rect b = elementsBox(r); b.right > in.left && b.left < in.right && b.bottom > in.top && b.top < in.bottom && !elementsSelected(r)) gElem.selected.push_back(r);
        return;
    }
    case ElementsHeld::Size: return elementsSizeTo(x, y, !(mods & draw::kAlt)), elementsPanelSync();
    case ElementsHeld::Move: {
        if (elementsLocked()) return void(elementsCancel());
        elementsPutBack();
        int dx = int(std::lround(x - gElem.fromX)), dy = int(std::lround(y - gElem.fromY));
        if (mods & (draw::kCtrl | draw::kSuper))  // (to the grid of 8 pixels)
            if (const ElementPlace p = elementsPlace(gElem.selected[0]); p.on) dx = (p.x + dx + 4) / 8 * 8 - p.x, dy = (p.y + dy + 4) / 8 * 8 - p.y;
        elementsMoveBy(dx, dy);
        gElem.guides.clear();
        if (!(mods & (draw::kCtrl | draw::kSuper | draw::kAlt))) {
            const auto beside = elementsBeside(gElem.part >= 0);
            const draw::Rect b = elementsHeldBox();
            const auto lines = [&](bool down) { const auto l = elementsLines(b, down); return std::vector<int>(l.begin(), l.end()); };
            if (const int sx = elementsSnap(lines(true), beside, true), sy = elementsSnap(lines(false), beside, false); sx || sy) elementsPutBack(), elementsMoveBy(dx + sx, dy + sy);
            elementsGuides(elementsHeldBox(), beside);
        }
        return elementsPanelSync();
    }
    default: return;
    }
}
bool elementsPictureResize(const std::string& name, int size) {
    const auto* p = elementsPicture(name);
    if (!p || p->settings.size == size) return false;
    stardraft::EffectPictureSettings s = p->settings;
    s.size = size;
    if (!mediaChangePicture(p->file, s)) return false;
    gElem.media.push_back({gTrigHist.at, mediaModel().undo.size()}), gElem.mediaRedo.clear();
    return true;
}
void elementsUp() {
    AppState& app = appState();
    app.drag = Drag::None, app.dirty = true;
    const ElementsHeld held = std::exchange(gElem.held, ElementsHeld::None);
    gElem.guides.clear();
    if (!elementsToolOn()) return;
    if (held == ElementsHeld::New) {
        const int tool = currentTool(app), l = int(std::min(gElem.fromX, gElem.toX)), t = int(std::min(gElem.fromY, gElem.toY)), w = int(std::abs(gElem.toX - gElem.fromX)), h = int(std::abs(gElem.toY - gElem.fromY));
        if (gElem.moved && (tool == EButton || tool == EBox) && w > 3 && h > 3) return elementsPut(tool, gElem.toX < gElem.fromX ? std::max(l, int(gElem.fromX) - 200) : l, gElem.toY < gElem.fromY ? std::max(t, int(gElem.fromY) - 100) : t, w, h, std::string(gElem.into));
        return elementsPut(tool, int(gElem.toX), int(gElem.toY), 0, 0, std::string(gElem.into));
    }
    if (held == ElementsHeld::Box) {
        gElem.part = -1;
        if (gElem.moved && !gElem.selected.empty()) setMessage(elementsSaid(L"Selected 1 element", L"Selected %1 elements", gElem.selected.size()));
        elementsPanelSync();
        return shellMenusChanged();
    }
    if (!gElem.moved) {  // (a click on a selected menu: the part there)
        if (const TriggerNode* n = elementsDrawing(); held == ElementsHeld::Move && gElem.again && n && n->actions.size() > 1)
            if (const int part = elementsPartAt(*n, gElem.fromX, gElem.fromY); part >= 0) elementsSelect(gElem.selected, part);
        return;
    }
    if (held == ElementsHeld::Move) elementsStore(elementsSaid(L"Moved 1 element", L"Moved %1 elements", gElem.part >= 0 ? 1 : gElem.selected.size()));
    else if (held == ElementsHeld::Size) {
        if (const int size = std::exchange(gElem.pictureSize, 0)) {
            if (elementsPictureResize(gElem.selected[0].name, size)) setMessage(tr(L"Changed the size"));
            return elementsPanelSync();
        }
        elementsStore(tr(L"Changed the size"));
    }
}
bool elementsCancel() {
    if (gElem.held == ElementsHeld::None) return false;
    if (gElem.held == ElementsHeld::Move || gElem.held == ElementsHeld::Size) elementsPutBack();
    if (gElem.held == ElementsHeld::Box) gElem.selected = gElem.before;
    gElem.held = ElementsHeld::None, gElem.pictureSize = 0, gElem.guides.clear();
    if (appState().drag == Drag::Elements) appState().drag = Drag::None;
    appState().dirty = true;
    elementsPanelSync();
    return true;
}
bool elementsSelectedAny() { return !gElem.selected.empty(); }
bool elementsDeselect() {  // (a part: its element stays selected)
    if (gElem.selected.empty()) return false;
    if (gElem.part >= 0) return elementsSelect(gElem.selected), true;
    return elementsSelect({}), true;
}
bool elementsEnter() {
    if (!elementsToolOn() || gElem.selected.size() != 1) return false;
    elementsFocusText();
    return true;
}
bool elementsDoubleClick(float x, float y) {
    if (!elementsToolOn() || currentTool(appState()) != ESelect || !elementsSync()) return false;
    const auto hit = elementsAt(x, y);
    if (!hit) return false;
    if (!(gElem.selected == std::vector<ElementRef>{*hit})) elementsSelect({*hit});
    if (const TriggerNode* n = elementsDrawing(); n && n->actions.size() > 1) elementsSelect(gElem.selected, elementsPartAt(*n, x, y));
    return elementsEnter();
}
bool elementsNudge(int dx, int dy) {
    if (gElem.selected.empty() || gElem.held != ElementsHeld::None || !elementsSync()) return false;
    if (elementsLocked()) return true;
    elementsMoveBy(dx, dy);
    gElem.pending = true;
    shellAfter(600, [now = ++gElem.typed] { if (now == gElem.typed) elementsFlush(); });  // (arrows one after the other are one step)
    appState().dirty = true;
    return elementsPanelSync(), true;
}

// --- The commands ---------------------------------------------------------------------------------------------------------------
enum class ElementsDo { Put, TakeOff, Triggers, Open, Fix, Unfix, Share, Unshare, Last = Unshare };
// Fixes an element to the player's screen, or to the map. It stays where it shows now, as far as all of it is on the screen.
void elementsFix(const ElementRef& r, bool screen) {
    ElementPlace p = elementsPlace(r);
    const TriggerNode* n = r.picture ? nullptr : elementNamed(r.name).node;
    if (!p.on || p.screen == screen || !n || !n->isDrawing()) return;
    p.screen = screen;
    elementsSetPlace(r, p);
}
// The drawings of `of` that can take turns: each player sees one of them at a time, and they share their sprites.
std::vector<TriggerNode*> elementsTurns(const std::vector<ElementRef>& of) {
    std::vector<TriggerNode*> out;
    for (const ElementRef& r : of)
        if (TriggerNode* n = r.picture ? nullptr : elementNamed(r.name).node; n && n->isDrawing()) out.push_back(n);
    const bool one = !out.empty() && !out[0]->variable.slot.empty() && std::all_of(out.begin(), out.end(), [&](const TriggerNode* n) { return n->variable.slot == out[0]->variable.slot; });
    return out.size() < 2 || one ? std::vector<TriggerNode*>{} : out;
}
// ... and the elements with buttons, for the offer when many sprites are in use.
std::vector<ElementRef> elementsMenus() {
    std::vector<ElementRef> out;
    for (const EffectAt& e : elementNodes(gTE.set))
        if (e.node->isDrawing() && !elementButtons(*e.node).empty()) out.push_back({false, e.node->name});
    return elementsTurns(out).empty() ? std::vector<ElementRef>{} : out;
}
void elementsShareAll(const std::vector<ElementRef>& of) {
    const auto all = elementsTurns(of);
    if (all.empty() || elementsLocked()) return;
    elementsFlush();
    std::string slot;
    std::set<std::string> used;
    for (const EffectAt& e : elementNodes(gTE.set)) used.insert(e.node->variable.slot);
    for (const TriggerNode* n : all)
        if (slot.empty()) slot = n->variable.slot;
    for (int k = 1; slot.empty(); ++k)
        if (const std::string s = "slot" + std::to_string(k); !used.count(s)) slot = s;
    for (TriggerNode* n : all) n->variable.slot = slot;
    bool start = false;
    for (const EffectAt& e : elementNodes(gTE.set))  // (one of them shows at map start)
        if (ElementPlace& p = e.node->variable.place; e.node->variable.slot == slot && p.on && p.atStart) p.atStart = !std::exchange(start, true);
    elementSlotsTidy();
    elementsStore(numbersIn(L"%1 elements show one at a time and share their sprites", {int(all.size())}));
}
void elementsDelete(const wchar_t* one = L"Deleted 1 element", const wchar_t* many = L"Deleted %1 elements") {
    if (gElem.selected.empty() || elementsLocked()) return;
    if (TriggerNode* n = elementsDrawing(); n && gElem.part >= 0 && n->actions.size() > 1) {
        n->actions.erase(n->actions.begin() + gElem.part);
        gElem.part = -1;
        return elementsStore(tr(L"Deleted the part"));
    }
    TriggerSet was = gTE.set;
    std::vector<std::vector<int>> paths;
    std::vector<std::string> files;
    for (const ElementRef& r : gElem.selected) {
        if (!r.picture) paths.push_back(elementNamed(r.name).path);
        else if (const auto* p = elementsPicture(r.name)) files.push_back(p->file), gTE.set.picturePlaces.erase(r.name);
    }
    std::erase_if(paths, [](const auto& p) { return p.empty(); });
    const size_t n = gElem.selected.size();
    if (!paths.empty()) gTE.set.removeAll(paths), elementSlotsTidy();
    gTE.sel = pathBesideEffects(was, gTE.sel);
    gElem.selected.clear(), gElem.part = -1;
    elementsStore();
    for (const std::string& f : files)
        for (size_t i = 0; i < projectMedia().pictures.size(); ++i)
            if (projectMedia().pictures[i].file == f) {
                if (mediaRemovePicture(i)) gElem.media.push_back({gTrigHist.at, mediaModel().undo.size()});
                break;
            }
    setMessage(elementsSaid(one, many, n));
    elementsPanelSync();
}
// The number at the end of a copy's text goes on: Button 3, Button 4.
void elementsNextText(const TriggerNode& n, TriggerCall& part) {
    std::string* text = elementsArg(part, "text");
    if (!text) return;
    size_t at = text->size();
    while (at > 0 && std::isdigit(static_cast<unsigned char>((*text)[at - 1]))) --at;
    if (at == text->size() || at == 0 || (*text)[at - 1] != ' ' || text->size() - at > 4) return;
    std::set<std::string> used;
    for (TriggerCall c : n.actions)
        if (const std::string* o = elementsArg(c, "text")) used.insert(*o);
    const std::string base = text->substr(0, at);
    for (int k = std::atoi(text->c_str() + at) + 1; used.count(*text); ++k) *text = base + std::to_string(k);
}
// A copy of the selected part, under it: as far from it as it is from the part above it, so that buttons make an even column. Under the
// column's last part when there are more, and the box around it gets larger.
bool elementsDuplicatePart() {
    TriggerNode* n = elementsDrawing();
    if (!n || gElem.part < 0 || n->actions.size() < 2) return false;
    if (elementsLocked()) return true;
    const draw::Rect b = elementsPartBox(*n, gElem.part);
    int gap = INT_MAX, y = 0;
    for (int i = 0; i < int(n->actions.size()); ++i)
        if (const draw::Rect o = elementsPartBox(*n, i); i != gElem.part && o.right > b.left && o.left < b.right && o.bottom <= b.top + 2) gap = std::min(gap, b.top - o.bottom);
    if (gap > 24) gap = 2;
    bool large = false;
    TriggerCall copy = n->actions[size_t(gElem.part)];
    const std::string *name = elementsArg(copy, "name"), *text = elementsArg(copy, "text");
    const bool follows = name && text && elementNameFollows(*name, *text);
    elementsNextText(*n, copy);
    if (const std::string to = follows ? elementNameOf(*elementsArg(copy, "text")) : std::string(); !to.empty()) *elementsArg(copy, "name") = to;
    elementsNamePart(*n, copy);
    draw::Rect to{b.left, b.bottom + gap, b.right, b.bottom + gap + b.height()};
    int around = -1;
    for (bool again = true; again;) {
        again = false;
        for (int i = 0; i < int(n->actions.size()); ++i) {
            const draw::Rect o = elementsPartBox(*n, i);
            if (n->actions[size_t(i)].def == "act.drawbox" && o.left <= b.left && o.top <= b.top && o.right >= b.right && o.bottom >= b.bottom) around = i;
            else if (o.right > to.left && o.left < to.right && o.bottom > to.top + 1 && o.top < to.bottom - 1) to.top = o.bottom + gap, to.bottom = to.top + b.height(), again = true;
        }
    }
    if (around >= 0) {
        const draw::Rect box = elementsPartBox(*n, around);
        int h = 0;
        if (const int more = to.bottom + 3 - box.bottom; more > 0 && elementsNumber(n->actions[size_t(around)], "h", h)) large = h + more > 100, elementsSetNumber(n->actions[size_t(around)], "h", std::min(100, h + more));
    }
    if (std::string* key = elementsArg(copy, "key")) *key = "none";  // (a hotkey is for one button)
    if (elementsNumber(copy, "y", y)) elementsSetNumber(copy, "y", y + to.top - b.top);
    n->actions.push_back(std::move(copy));
    gElem.part = int(n->actions.size()) - 1;
    elementsStore(large ? tr(L"Duplicated the part. The box cannot be higher than 100 pixels.") : tr(L"Duplicated the part"));
    return true;
}
std::vector<ElementsClip> elementsPicked() {
    std::vector<ElementsClip> out;
    for (const ElementRef& r : gElem.selected)
        if (const TriggerNode* n = r.picture ? nullptr : elementNamed(r.name).node) out.push_back({*n, n->name});
    return out;
}
// Copies go on the map and are selected; (x, y): the upper left corner of them all.
void elementsPaste(const std::vector<ElementsClip>& from, const std::pair<int, int>* at, const wchar_t* one, const wchar_t* many) {
    if (from.empty()) return setMessage(tr(L"A map can show each picture once. To show it again, add its file again."));
    if (elementsLocked()) return;
    int l = INT_MAX, t = INT_MAX;
    for (const ElementsClip& c : from)
        if (const ElementPlace p = elementsOnMap(c.node.variable.place); p.on) l = std::min(l, p.x), t = std::min(t, p.y);
    std::vector<ElementRef> sel;
    for (const ElementsClip& c : from) {
        TriggerNode n = c.node;
        if (at && n.variable.place.on) elementCopyPlace(n, at->first - l, at->second - t);
        else elementCopyPlace(n);
        if (std::string name = elementAdd(std::move(n), "element"); !name.empty()) sel.push_back({false, std::move(name)});
    }
    elementSlotsTidy();
    gElem.selected = std::move(sel), gElem.part = -1;
    elementsStore(elementsSaid(one, many, gElem.selected.size()));
}
// The map goes to an element that is out of view.
void elementsLookAt(const ElementRef& r) {
    AppState& app = appState();
    int w = 0, h = 0;
    viewSize(w, h);
    if (w <= 0 || h <= 0 || app.zoom <= 0 || !elementsPlace(r).on) return;
    const draw::Rect b = elementsBox(r);
    const float vw = float(w) / app.zoom, vh = float(h) / app.zoom;
    if (float(b.right) >= app.camX && float(b.left) <= app.camX + vw && float(b.bottom) >= app.camY && float(b.top) <= app.camY + vh) return;
    app.camX = float(b.left + b.right) / 2 - vw / 2, app.camY = float(b.top + b.bottom) / 2 - vh / 2;
    clampCamera();
}
// A new element when the map is small on the screen: the map gets its actual size there, or its text cannot be read.
void elementsReadable(const ElementRef& r) {
    AppState& app = appState();
    int w = 0, h = 0;
    viewSize(w, h);
    if (w <= 0 || h <= 0 || app.zoom >= 0.75f || !elementsPlace(r).on) return;
    mapZoomGlideStop();
    const draw::Rect b = elementsBox(r);
    app.gameView = false, app.zoom = 1, app.camX = float(b.left + b.right) / 2 - float(w) / 2, app.camY = float(b.top + b.bottom) / 2 - float(h) / 2;
    clampCamera();
    app.dirty = true;
}
bool elementsPasteGray() { return gElementsClip.empty(); }
void elementsRename(const ElementRef& r, const std::string& to) {
    if (to.empty() || to == r.name || elementsLocked()) return;
    elementsFlush();
    ElementRef now = r;
    if (r.picture) {
        for (size_t i = 0; i < projectMedia().pictures.size(); ++i)
            if (projectMedia().pictures[i].name == r.name) {
                if (mediaRenamePicture(i, to)) gElem.media.push_back({gTrigHist.at, mediaModel().undo.size()}), now.name = to;
                break;
            }
    } else {
        effectRename(r.name, to);
        if (!elementNamed(r.name).node && elementNamed(to).node) now.name = to;
    }
    for (ElementRef& s : gElem.selected)
        if (s == r) s = now;
    appState().dirty = true;
    elementsPanelSync();
}
// A part's name: the blocks that use it follow.
void elementsRenamePart(const std::string& name, int part, const std::string& from, const std::string& to) {
    TriggerNode* n = elementNamed(name).node;
    std::string* now = n && part < int(n->actions.size()) ? elementsArg(n->actions[size_t(part)], "name") : nullptr;
    if (!now || *now != from) return;
    const auto refuse = [](const std::wstring& why) { setMessage(why), elementsPanelSync(); };
    if (to.find('/') != std::string::npos) return refuse(tr(L"Type a name without the character /"));
    for (TriggerCall& c : n->actions)
        if (const std::string* o = elementsArg(c, "name"); o && *o == to) return refuse(tr(L"Another part has this name: ") + widen(to));
    *now = to;
    gTE.set.renamePart(name, from, to);
    elementsStore();
}
void elementsAskName(const ElementRef& r) {
    std::wstring name = widen(r.name);
    if (prompt(L"Rename element", name)) elementsRename(r, narrow(name));
}
void elementsShowTriggers(const ElementRef& r);  // (core/views_elements_panel.inc)
void elementsDo(ElementsDo what) {
    if (!elementsSync() || gElem.selected.empty()) return;
    elementsFlush();
    const ElementRef r = gElem.selected[0];
    switch (what) {
    case ElementsDo::Put: {
        if (elementsLocked()) return;
        const AppState& app = appState();
        int w = 0, h = 0;
        viewSize(w, h);
        int x = int(app.camX + float(w) / app.zoom / 2), y = int(app.camY + float(h) / app.zoom / 2);
        for (const ElementRef& s : gElem.selected) {
            if (elementsPlace(s).on) continue;
            ElementPlace p{true, x, y};
            elementsSetPlace(s, p), x += 16, y += 16;
        }
        return elementsStore(elementsSaid(L"Put 1 element on the map", L"Put %1 elements on the map", gElem.selected.size()));
    }
    case ElementsDo::TakeOff:
        if (elementsLocked()) return;
        for (const ElementRef& s : gElem.selected) elementsSetPlace(s, {});
        return elementsStore(elementsSaid(L"Removed 1 element from the map", L"Removed %1 elements from the map", gElem.selected.size()));
    case ElementsDo::Triggers: {  // (it has some: the list of them)
        bool shown = false;
        std::set<std::string> clicks;
        if (!elementUses(r.name, r.picture, shown, clicks).empty()) return elementsShowTriggers(r);
        elementAddTriggers(r.name, r.picture);
        return elementsPanelSync();
    }
    case ElementsDo::Share: return elementsShareAll(gElem.selected);
    case ElementsDo::Unshare:
        elementShare(r.name, {});
        return elementsPanelSync();
    case ElementsDo::Open:
        if (gElementsHost.open) gElementsHost.open(r.name, r.picture ? elementsPicture(r.name)->file : std::string());
        return;
    case ElementsDo::Fix:
    case ElementsDo::Unfix:
        if (elementsLocked()) return;
        for (const ElementRef& s : gElem.selected) elementsFix(s, what == ElementsDo::Fix);
        return elementsStore(tr(what == ElementsDo::Fix ? L"Fixed to the player's screen" : L"Fixed to the map"));
    }
}
MenuModel elementsMenu(bool onElement) {
    MenuModel m;
    const bool none = !onElement || gElem.selected.empty(), one = !none && gElem.selected.size() == 1;
    m.push_back(menuItem(ID_EDIT_CUT, L"Cu&t", L"Ctrl+X", none)), m.push_back(menuItem(ID_EDIT_COPY, L"&Copy", L"Ctrl+C", none));
    m.push_back(menuItem(ID_EDIT_PASTE, L"&Paste", L"Ctrl+V", elementsPasteGray()));
    m.push_back(menuItem(ID_EDIT_DUPLICATE, L"D&uplicate", L"Ctrl+D", none)), m.push_back(menuItem(ID_EDIT_DELETE, L"&Delete", L"Del", none));
    m.push_back(menuSeparator());
    m.push_back(menuItem(ID_EDIT_SELECTALL, L"Select &all", L"Ctrl+A"));
    if (none) return m;
    m.push_back(menuSeparator());
    const auto item = [&](ElementsDo what, const wchar_t* label, bool gray = false) { m.push_back(menuItem(ID_ELEMENTS_CMD + int(what), label, {}, gray)); };
    m.push_back(menuItem(ID_EDIT_RENAME, L"Rename\x2026", {}, !one));
    if (elementsPlace(gElem.selected[0]).on) item(ElementsDo::TakeOff, L"Remove from map");
    else item(ElementsDo::Put, L"Put on map");
    if (std::any_of(gElem.selected.begin(), gElem.selected.end(), [](const ElementRef& r) { const TriggerNode* n = r.picture ? nullptr : elementNamed(r.name).node; return n && n->isDrawing() && n->variable.place.on; }))
        elementsFixed(gElem.selected[0]) ? item(ElementsDo::Unfix, L"Fix to map") : item(ElementsDo::Fix, L"Fix to player's screen");
    if (!elementsTurns(gElem.selected).empty()) item(ElementsDo::Share, L"Share sprites");
    if (const TriggerNode* n = elementsDrawing(); n && !n->variable.slot.empty()) item(ElementsDo::Unshare, L"Use its own sprites");
    bool shown = false;
    std::set<std::string> clicks;
    item(ElementsDo::Triggers, one && !elementUses(gElem.selected[0].name, gElem.selected[0].picture, shown, clicks).empty() ? L"Triggers" : L"Add triggers", !one), item(ElementsDo::Open, L"Open element", !one);
    return m;
}
bool elementsMenuPick(int pick) {
    if (pick < ID_ELEMENTS_CMD || pick > ID_ELEMENTS_CMD + int(ElementsDo::Last)) return false;
    return elementsDo(ElementsDo(pick - ID_ELEMENTS_CMD)), true;
}
MenuModel elementsMapMenu(float wx, float wy) {
    if (!elementsToolOn() || !elementsSync()) return {};
    const auto hit = elementsAt(wx, wy);
    if (hit && !elementsSelected(*hit)) elementsSelect({*hit});
    return elementsMenu(hit.has_value());
}
bool elementsCommand(int id) {
    AppState& app = appState();
    if (app.mode != Mode::Elements || (id != ID_EDIT_DELETE && id != ID_EDIT_CUT && id != ID_EDIT_COPY && id != ID_EDIT_PASTE && id != ID_EDIT_DUPLICATE && id != ID_EDIT_SELECTALL && id != ID_EDIT_RENAME))
        return false;
    if (!elementsToolOn() || gElem.held != ElementsHeld::None || !elementsSync()) return true;
    elementsFlush();
    switch (id) {
    case ID_EDIT_DELETE: elementsDelete(); break;
    case ID_EDIT_CUT:
    case ID_EDIT_COPY:
        if (gElem.selected.empty()) return setMessage(tr(L"Select the elements to copy first")), true;
        if (elementsPicked().empty()) return setMessage(tr(L"A map can show each picture once. To show it again, add its file again.")), true;
        gElementsClip = elementsPicked();
        if (id == ID_EDIT_CUT) elementsDelete(L"Cut 1 element", L"Cut %1 elements");
        else setMessage(elementsSaid(L"Copied 1 element", L"Copied %1 elements", gElementsClip.size()));
        break;
    case ID_EDIT_PASTE: {
        if (gElementsClip.empty()) break;
        std::pair<int, int> at;
        if (app.mouseIn) {
            float x = 0, y = 0;
            toWorld(app.mouseX, app.mouseY, x, y);
            at = {int(x), int(y)};
        }
        if (!inSelection()) enterSelection();
        elementsPaste(gElementsClip, app.mouseIn ? &at : nullptr, L"Pasted 1 element", L"Pasted %1 elements");
        break;
    }
    case ID_EDIT_DUPLICATE:
        if (!elementsDuplicatePart() && !gElem.selected.empty()) elementsPaste(elementsPicked(), nullptr, L"Duplicated 1 element", L"Duplicated %1 elements");
        break;
    case ID_EDIT_RENAME:
        if (gElem.selected.size() == 1) elementsAskName(gElem.selected[0]);
        break;
    case ID_EDIT_SELECTALL:
        if (!inSelection()) enterSelection();
        elementsSelect(elementsPlaced());
        setMessage(elementsSaid(L"Selected 1 element", L"Selected %1 elements", gElem.selected.size()));
        break;
    }
    return true;
}

// From the Elements workspace: the map in this mode, with the element selected. With no place yet, it goes in the middle of the view.
void elementsShowOnMap(const std::string& name, bool picture) {
    setWorkspace(Workspace::Map);
    if (!appState().ed || !appState().ed->isOpen()) return;
    setMode(Mode::Elements);
    const ElementRef r{picture, name};
    if (!elementsToolOn() || !elementsSync() || !elementsThere(r)) return;
    if (!inSelection()) enterSelection();
    elementsSelect({r});
    if (!elementsPlace(r).on) elementsDo(ElementsDo::Put);
    elementsReadable(r), elementsLookAt(r);
}
// The tool of New element: a ready-made element (0 and up), or one part. The next click on the map puts it there.
void elementsPickNew(int tool, int ready = 0) {
    AppState& app = appState();
    if (app.mode != Mode::Elements) setMode(Mode::Elements);
    if (!elementsToolOn()) return;
    gElem.preview = ElementsPreview::Edit, gElem.ready = ready;
    app.toolByMode[int(Mode::Elements)] = tool, app.dirty = true;
    setMessage(tr(L"Click the map to put it there"));
    shellToolsChanged(), updateStatus(), elementsPanelSync(), shellFocusView();
}
std::vector<kit::MenuItem> elementsNewItems() {
    std::vector<kit::MenuItem> m;
    const auto item = [&](const wchar_t* label, UiIcon icon, int tool, int ready = 0) { m.emplace_back().label = tr(label), m.back().icon = int(icon), m.back().run = [tool, ready] { elementsPickNew(tool, ready); }; };
    for (int i = 0; i < int(std::size(kReadyElements)); ++i) item(kReadyElements[i].title, kReadyElements[i].icon, EMenu, i);
    m.emplace_back().separator = true;
    item(L"Text", UiIcon::DatStrings, EText), item(L"Button", UiIcon::DatButtons, EButton), item(L"Icon", UiIcon::DatIcons, EIcon), item(L"Box", UiIcon::Rect, EBox);
    m.emplace_back().separator = true;
    item(L"Picture\x2026", UiIcon::FilePicture, EPicture);
    return m;
}

// --- Undo: a picture's size, name and file are steps of the project's lists -----------------------------------------------------
bool elementsPictureNext(bool redo) {
    const auto& v = redo ? gElem.mediaRedo : gElem.media;
    return elementsSteps() && !v.empty() && v.back().at == gTrigHist.at && mediaCanUndo(redo) && mediaModel().undo.size() == v.back().steps - (redo ? 1 : 0);
}
bool elementsCanUndo(bool redo) { return gElem.pending || elementsPictureNext(redo) || trigCanUndo(redo); }
// True: the step was a picture's.
bool elementsPictureUndo(bool redo, size_t) {
    elementsFlush();
    if (!elementsPictureNext(redo)) return false;
    auto &from = redo ? gElem.mediaRedo : gElem.media, &to = redo ? gElem.media : gElem.mediaRedo;
    to.push_back(from.back()), from.pop_back();
    mediaUndo(redo);
    picturesCheck();
    elementsChanged();
    return true;
}

// --- Pictures from files ----------------------------------------------------------------------------------------------------------
void elementsPictureAtMouse() {
    const AppState& app = appState();
    if (!app.mouseIn) return void(gElem.pictureAt = {-1, -1});
    float x = 0, y = 0;
    toWorld(app.mouseX, app.mouseY, x, y);
    gElem.pictureAt = {int(x), int(y)};
}
// The pictures that were just added go on the map. False: this mode is not on.
bool elementsPlacePictures(const std::vector<std::string>& files) {
    if (!elementsSteps() || !elementsSync()) return false;
    gElem.media.push_back({gTrigHist.at, mediaModel().undo.size()});
    auto [x, y] = std::exchange(gElem.pictureAt, {-1, -1});
    if (x < 0) {
        const AppState& app = appState();
        int w = 0, h = 0;
        viewSize(w, h);
        x = int(app.camX + float(w) / app.zoom / 2), y = int(app.camY + float(h) / app.zoom / 2);
    }
    std::vector<ElementRef> sel;
    for (const std::string& f : files)
        for (const auto& p : projectMedia().pictures)
            if (p.file == f) sel.push_back({true, p.name}), elementsSetPlace(sel.back(), {true, x, y}), x += 32, y += 32;
    gElem.selected = std::move(sel), gElem.part = -1;
    elementsToSelect();
    elementsStore(elementsSaid(L"Put 1 element on the map", L"Put %1 elements on the map", gElem.selected.size()));
    return true;
}

// --- On the map ---------------------------------------------------------------------------------------------------------------------
constexpr int kElementsConsole = 346;  // a click below this line of the screen is on the game's console (src/drawing.cpp: sd_dwButton)
void elementsTickLater() {  // (pictures and effects play: the next frame)
    static bool waits = false;
    if (waits) return;
    waits = shellAfter(84, [] {
        waits = false;
        if (elementsSteps()) appState().dirty = true;
    });
}
void elementsPaint(draw::Canvas& c, draw::Rect view) {
    AppState& app = appState();
    if (!elementsToolOn() || app.zoom <= 0 || mapHeld() || !elementsSync()) return;
    const float zoom = app.zoom, ox = float(view.left) - app.camX * zoom, oy = float(view.top) - app.camY * zoom;
    const auto onScreen = [&](draw::Rect b) {
        return draw::Rect{int(std::lround(ox + float(b.left) * zoom)), int(std::lround(oy + float(b.top) * zoom)), int(std::lround(ox + float(b.right) * zoom)), int(std::lround(oy + float(b.bottom) * zoom))};
    };
    const bool edit = gElem.preview == ElementsPreview::Edit;
    float mx = -1, my = -1;
    if (app.mouseIn) toWorld(app.mouseX, app.mouseY, mx, my);
    c.pushClip(gameViewClip(view));
    bool plays = false;
    const auto placed = elementsPlaced();
    if (std::any_of(placed.begin(), placed.end(), elementsFixed) || currentTool(app) == EMenu) {  // the player's screen, and the part of it that the game's console covers
        const draw::Rect s = elementsScreen(), q = onScreen(s), low = onScreen({s.left, s.top + kElementsConsole, s.right, s.bottom});
        c.fill(low, draw::rgb(0, 0, 0), 110);
        c.frame({q.left - 1, q.top - 1, q.right + 1, q.bottom + 1}, draw::rgb(0, 0, 0)), c.frame(q, kAccent);
        if (s.width() > 640) {  // (a wide screen: what each player sees; the names are over the frame, where no element is)
            const int x = onScreen({s.left + 640, 0, 0, 0}).left;
            c.line(x, q.top, x, q.bottom, kAccent, 1, draw::LineStyle::Dot);
            if (const std::wstring t = tr(L"Only on a wide screen, in HD"); c.measure(t) + scale(12) < q.right - x) c.text({x + scale(6), q.top - scale(22), q.right, q.top}, t, kText, draw::kMiddle);
        }
        c.text({q.left + scale(8), low.top, q.right, low.top + scale(22)}, tr(L"Game console"), kText, draw::kMiddle | draw::kEllipsis);
        c.text({q.left + scale(2), q.top - scale(22), q.right, q.top}, tr(L"Player's screen"), kText, draw::kMiddle | draw::kEllipsis);
    }
    for (const ElementRef& r : placed) {
        const ElementPlace p = elementsPlace(r);
        const bool start = r.picture || p.atStart;
        if (gElem.preview == ElementsPreview::Start && !start) continue;
        ElementArt* a = nullptr;
        float grow = 1;
        if (r.picture) {
            const auto* pic = elementsPicture(r.name);
            a = elementsPictureArt(*pic);
            const auto* d = pictureDots(*pic) ? pictureDots(*pic) : pictureLastDots(pic->file);
            const int size = gElem.pictureSize && elementsSelected(r) ? gElem.pictureSize : pic->settings.size;
            if (d) grow = float(size) / float(std::max({1, d->width, d->height})), plays |= d->frames.size() > 1;
        } else if (const TriggerNode* n = elementNamed(r.name).node; n->isDrawing()) a = &elementsDrawingArt(*n, edit || mx < 0 ? -1 : elementsPartAt(*n, mx, my));
        else a = elementsEffectArt(*n), plays |= a != nullptr;
        const draw::Rect box = onScreen(elementsBox(r));
        if (a && a->any) {
            const float x = float(p.x) + float(a->dx) * grow, y = float(p.y) + float(a->dy) * grow;
            const draw::Rect to = onScreen({int(std::lround(x)), int(std::lround(y)), int(std::lround(x + float(a->w) * grow)), int(std::lround(y + float(a->h) * grow))});
            const bool smooth = to.width() < a->bitmap.width() || r.picture || a->dx;  // (a drawing that is larger than its pixels has sharp ones)
            draw::Bitmap& art = to.width() > 0 && to.height() > 0 && to.width() < a->bitmap.width() && to.height() < a->bitmap.height() ? elementsSmaller(*a, to.width(), to.height()) : a->bitmap;
            if (to.right > view.left && to.left < view.right && to.bottom > view.top && to.top < view.bottom)
                c.bitmap(art, {0, 0, art.width(), art.height()}, to, smooth, edit && !start ? 120 : 255);
        } else if (edit) {  // (its picture is not ready, or it has nothing to show: its place)
            c.frame(box, kDim), c.text(box, widen(r.name), kDim, draw::kMiddle | draw::kCenter | draw::kEllipsis | draw::kAsIs);
        }
        if (!edit || !elementsSelected(r)) continue;
        const int m = scale(3);
        const draw::Rect f{box.left - m, box.top - m, box.right + m, box.bottom + m};
        c.frame({f.left - 1, f.top - 1, f.right + 1, f.bottom + 1}, draw::rgb(0, 0, 0)), c.frame(f, gElem.part >= 0 ? kBorderHot : kAccent);
        if (const TriggerNode* n = elementsDrawing(); n && gElem.part >= 0) {
            const draw::Rect q = onScreen(elementsPartBox(*n, gElem.part));
            c.frame({q.left - 1, q.top - 1, q.right + 1, q.bottom + 1}, kAccent);
        }
    }
    draw::Rect sized;
    if (edit && elementsSizable(sized) && gElem.held != ElementsHeld::Move) {
        if (gElem.pictureSize) {
            const ElementPlace p = elementsPlace(gElem.selected[0]);
            const auto* pic = elementsPicture(gElem.selected[0].name);
            const int w = sized.width() * gElem.pictureSize / std::max(1, pic->settings.size), h = sized.height() * gElem.pictureSize / std::max(1, pic->settings.size);
            sized = {p.x - w / 2, p.y - h / 2, p.x - w / 2 + w, p.y - h / 2 + h};
        }
        const draw::Rect q = onScreen(sized);
        for (int k = 0; k < 4; ++k) {
            const auto [hx, hy] = elementsCorner(q, k);
            const int d = scale(4);
            c.fill({hx - d - 1, hy - d - 1, hx + d + 1, hy + d + 1}, draw::rgb(0, 0, 0)), c.fill({hx - d, hy - d, hx + d, hy + d}, kAccent);
        }
    }
    const int tool = currentTool(app);
    const auto drawn = [&] {  // (a button or a box: not larger than it can be)
        float x = gElem.toX, y = gElem.toY;
        if (gElem.held == ElementsHeld::New) x = std::clamp(x, gElem.fromX - 200, gElem.fromX + 200), y = std::clamp(y, gElem.fromY - 100, gElem.fromY + 100);
        const int l = int(std::min(gElem.fromX, x)), t = int(std::min(gElem.fromY, y));
        return draw::Rect{l, t, l + std::max(1, int(std::abs(x - gElem.fromX))), t + std::max(1, int(std::abs(y - gElem.fromY)))};
    };
    if (gElem.held == ElementsHeld::Box || (gElem.held == ElementsHeld::New && gElem.moved && (tool == EButton || tool == EBox))) {
        const draw::Rect q = onScreen(drawn());
        c.fill(q, kAccent, 40), c.frame(q, kAccent);
    }
    const auto note = [&](int x, int y, const std::wstring& text) {  // (small, over the map: what a drag or a click does)
        const int w = c.measure(text) + scale(10), h = scale(20);
        x = std::clamp(x, view.left + 2, std::max(view.left + 2, view.right - w - 2)), y = std::clamp(y, view.top + 2, std::max(view.top + 2, view.bottom - h - 2));
        c.fill({x, y, x + w, y + h}, kPanel, 225), c.text({x, y, x + w, y + h}, text, kText, draw::kMiddle | draw::kCenter | draw::kAsIs);
    };
    if (app.mouseIn && gElem.held == ElementsHeld::None && tool != ESelect && tool != EPicture) {  // (what a click puts there)
        std::vector<TriggerCall> one;
        if (tool != EMenu) one.push_back(elementsNewPart(tool, 0, 0));
        TriggerNode n = tool == EMenu ? elementReady(gElem.ready) : elementDrawing("", std::move(one));
        n.name = "\x01new";  // (no element has this name)
        ElementArt& a = elementsDrawingArt(n, -1);
        int nx = int(mx), ny = int(my);
        if (tool == EMenu) {  // (a ready-made element goes on the player's screen: all of it is in the frame)
            const draw::Rect in = elementsScreen();
            nx = std::clamp(nx, in.left, std::max(in.left, in.right - a.w)), ny = std::clamp(ny, in.top, std::max(in.top, in.bottom - a.h));
        }
        const draw::Rect to = onScreen({nx, ny, nx + a.w, ny + a.h});
        if (a.any && to.width() > 0 && to.height() > 0) {
            draw::Bitmap& art = to.width() < a.bitmap.width() && to.height() < a.bitmap.height() ? elementsSmaller(a, to.width(), to.height()) : a.bitmap;
            c.bitmap(art, {0, 0, art.width(), art.height()}, to, false, 170);
        }
        if (zoom < 0.75f) c.frame({to.left - 1, to.top - 1, to.right + 1, to.bottom + 1}, kAccent);  // (small on the screen: its place)
    }
    if (edit && app.mouseIn && gElem.held == ElementsHeld::None && gElem.hover && elementsThere(*gElem.hover)) {
        const TriggerNode* n = gElem.hoverPart >= 0 ? elementsDrawing() : nullptr;
        if (n && gElem.hoverPart < int(n->actions.size()) && gElem.hoverPart != gElem.part) c.frame(onScreen(elementsPartBox(*n, gElem.hoverPart)), kBorderStrong);
        else if (!elementsSelected(*gElem.hover)) {
            const draw::Rect b = onScreen(elementsBox(*gElem.hover));
            c.frame({b.left - scale(3), b.top - scale(3), b.right + scale(3), b.bottom + scale(3)}, kBorderStrong);
            note(b.left - scale(3), b.top - scale(26), widen(gElem.hover->name));
        }
    }
    if (tool != ESelect && app.mouseIn && !gElem.into.empty() && elementNamed(gElem.into).node) {  // (the element that gets the part)
        const draw::Rect b = onScreen(elementsBox({false, gElem.into}));
        c.frame({b.left - scale(3), b.top - scale(3), b.right + scale(3), b.bottom + scale(3)}, kAccent);
        note(b.left - scale(3), b.top - scale(26), mediaText(L"Add to %s", widen(gElem.into)));
    }
    for (const auto& g : gElem.guides) {
        const draw::Rect l = onScreen(g.down ? draw::Rect{g.at, g.from, g.at, g.to} : draw::Rect{g.from, g.at, g.to, g.at});
        c.line(l.left, l.top, l.right, l.bottom, kTrigAmber);
    }
    if (gElem.moved && gElem.held == ElementsHeld::Size && !gElem.pictureSize) {
        if (const TriggerNode* n = elementsDrawing(); n && elementsPart(*n) >= 0 && n->actions[size_t(elementsPart(*n))].def != "act.drawtext") {
            const draw::Rect b = elementsPartBox(*n, elementsPart(*n)), q = onScreen(b);
            note(q.right + scale(8), q.bottom + scale(8), std::to_wstring(b.width() - 2) + L" x " + std::to_wstring(b.height() - 2));
        }
    } else if (gElem.moved && gElem.held == ElementsHeld::New && (tool == EButton || tool == EBox)) {
        const draw::Rect q = drawn(), on = onScreen(q);
        note(on.right + scale(8), on.bottom + scale(8), std::to_wstring(q.width()) + L" x " + std::to_wstring(q.height()));
    }
    c.popClip();
    if (plays) elementsTickLater();
}
draw::Cursor elementsCursor(int sx, int sy) {
    float x = 0, y = 0;
    toWorld(sx, sy, x, y);
    if (gElem.held == ElementsHeld::Move) return draw::Cursor::SizeAll;
    const int k = gElem.held == ElementsHeld::Size ? gElem.corner : gElem.held == ElementsHeld::None && currentTool(appState()) == ESelect ? elementsCornerAt(x, y) : -1;
    if (k >= 0) return k % 2 ? draw::Cursor::SizeNESW : draw::Cursor::SizeNWSE;
    if (gElem.held == ElementsHeld::None && currentTool(appState()) == ESelect && elementsSync())
        if (const auto hit = elementsAt(x, y); hit && elementsSelected(*hit)) return draw::Cursor::SizeAll;
    return draw::Cursor::Arrow;
}

// The picture of a drawing in `r`, as large as it fits (2 times its size at most); the icon without the game's fonts.
void elementsPaintNode(draw::Canvas& c, draw::Rect r, const TriggerNode& n, UiIcon icon) {
    ElementArt& a = elementsDrawingArt(n, -1);
    if (!a.any || a.w <= 0 || a.h <= 0) return c.icon(r, int(icon), kitpaint::kPictureDim, scale(20));
    const float k = std::min({2.0f * float(scale(100)) / 100, float(r.width()) / float(a.w), float(r.height()) / float(a.h)});
    const int w = std::max(1, int(float(a.w) * k)), h = std::max(1, int(float(a.h) * k)), x = r.left + (r.width() - w) / 2, y = r.top + (r.height() - h) / 2;
    draw::Bitmap& art = w < a.bitmap.width() && h < a.bitmap.height() ? elementsSmaller(a, w, h) : a.bitmap;
    c.bitmap(art, {0, 0, art.width(), art.height()}, {x, y, x + w, y + h}, false, 255);
}
#include "views_elements_panel.inc"  // the Elements panel: the list, the sprites, the preview and the look of the selected one
