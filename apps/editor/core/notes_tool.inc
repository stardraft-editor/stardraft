// Map notes (docs/spec/map-objects.md, "Map notes"; the file and the geometry: stardraft/map_notes.h): lines, shapes,
// texts and images over the terrain, to plan the map. The Notes mode's tools draw, erase, select and move them; the notes show in
// every mode (View > Map content > Notes). A change is one undo step (the notes are a file of the map's archive). The
// brush, the shapes and the Erase brush repeat with the symmetry, as terrain does; a text or an image does not. The panel with
// the color, the thickness, the text's look and the list of the notes: core/views_notes.inc. The text is typed in a field on the map (sdl_notes.inc).

// What the next note gets (kept in the settings: core/app_settings.inc).
struct NotesStyle {
    int color = 0xFFD21E;  // 0xRRGGBB
    int width = 12, eraser = 48, fill = 30, textSize = 28;  // map pixels; fill: percent
    bool background = false, shadow = true;
    int transparency = 50;  // an image's, percent
};
NotesStyle gNotesStyle;
constexpr int kNotesMaxWidth = 96, kNotesMaxEraser = 256, kNotesMaxText = 128;
enum class NotesPart { Color, Width, Fill, TextSize, Background, Shadow, Transparency };

enum class NotesHeld { None, Draw, Erase, Box, Move, Size };
struct NotesState {
    const Editor* ed = nullptr;
    uint64_t revision = 0;
    bool waiting = false;   // the map's files are still being read
    bool readable = true;   // (false: the file is of a newer version; the notes do not change)
    Bytes raw;              // the file that `notes` is
    MapNotes notes;
    struct Shown {          // what the paint made of a note
        std::vector<std::array<NotePoint, 4>> pieces;
        NoteBox box;
    };
    std::vector<Shown> shown;     // (empty: made again at the next paint)
    std::vector<int> selected;    // places in notes.items, each once
    NotesHeld held = NotesHeld::None;
    MapNote::Points points;       // Draw: the line so far (a box: its two corners)
    MapNote::Points corners;      // Polygon: the corners so far
    float fromX = 0, fromY = 0, toX = 0, toY = 0;  // Box and Move
    std::vector<int> before;      // Box with Shift: what was selected
    bool moved = false, changed = false;
    int corner = 0;               // Size: the corner that the mouse holds (0 to 3: top left, top right, bottom right, bottom left)
    MapNote sized;                // Size: the image as it will be
    int textUnder = -1;           // Move: the text that a click without a drag opens (the Text tool)
    // The text being typed: its place in notes.items, or -1 for a new one.
    bool editing = false;
    int editIndex = -1;
    uint32_t editId = 0;
    MapNote draft;
};
NotesState gNotes;
std::vector<MapNote> gNotesClip;
std::map<uint32_t, Bytes> gNotesPictures;  // the pictures' files of gNotesClip and of an image that is added: notesStore puts them in the map
void shellNotesCommit();        // (sdl_notes.inc: the text of the open field goes on the map)
void shellNotesEdit(bool on);  // (sdl_notes.inc: the field on the map opens with gNotes.draft, or closes)
void notesPanelChanged();      // (core/views_notes.inc)

bool notesToolOn() {
    const AppState& app = appState();
    return app.mode == Mode::Notes && app.ed && app.ed->isOpen();
}
bool notesStrokeTool(int tool) { return tool != NSelect && tool != NErase && tool != NText; }
bool notesFillTool(int tool) {
    return tool == NContour || tool == NPolygon || tool == NRectFill || tool == NEllipseFill || tool == NDiamondFill;
}
bool notesBoxTool(int tool) { return tool >= NRect && tool <= NDiamondFill; }
int notesTerrainTool(int tool) {  // (the terrain shape with the same outline: shapeBoxPoints, shapeSquare)
    switch (tool) {
    case NRect: return TRect;
    case NRectFill: return TRectFill;
    case NEllipse: return TEllipse;
    case NEllipseFill: return TEllipseFill;
    case NDiamond: return TDiamond;
    default: return TDiamondFill;
    }
}

void notesStopEdit() {
    if (!gNotes.editing) return;
    gNotes.editing = false, gNotes.editIndex = -1;
    shellNotesEdit(false);
}

std::vector<int> notesPlaces(const std::vector<uint32_t>& ids) {
    std::vector<int> out;
    for (uint32_t id : ids)
        for (size_t i = 0; i < gNotes.notes.items.size(); ++i)
            if (gNotes.notes.items[i].id == id) out.push_back(int(i));
    return out;
}
// A gesture that holds notes: another person's edits of a shared map wait for its end (sdl_collab.inc).
bool notesHeld() { return gNotes.held != NotesHeld::None && gNotes.held != NotesHeld::Draw; }

// --- Hidden notes -----------------------------------------------------------------------------------------------------
// As the hidden locations (core/hidden_locations.inc): the map's data keeps the ids ("HiddenNotes"), with no undo step and no
// change of the notes; in a shared map each person hides their own. A selected one shows.
struct NotesHidden {
    const Editor* ed = nullptr;
    std::set<uint32_t> ids;
};
NotesHidden gNotesHidden;
std::set<uint32_t>& notesHiddenIds() {
    const Editor* ed = appState().ed.get();
    if (gNotesHidden.ed != ed) {
        gNotesHidden = {ed, {}};
        if (ed)
            if (const auto v = ed->mapValue("HiddenNotes"))
                if (const auto* l = std::get_if<std::vector<std::string>>(&*v))
                    for (const std::string& s : *l) gNotesHidden.ids.insert(uint32_t(std::strtoul(s.c_str(), nullptr, 10)));
    }
    return gNotesHidden.ids;
}
bool notesHidden(int i) { return notesHiddenIds().count(gNotes.notes.items[size_t(i)].id) != 0; }
// A click or a box finds it: not hidden, not locked.
bool notesFree(int i) { return !gNotes.notes.items[size_t(i)].locked && !notesHidden(i); }

// --- The images' pictures --------------------------------------------------------------------------------------------------
struct NotesPicture {
    std::vector<std::unique_ptr<draw::Bitmap>> sizes;  // the picture, then each time half as large (none: it cannot be read)
};
std::map<uint32_t, NotesPicture> gNotesShownPictures;  // of the open map, by their ids
// The picture for a place `w` pixels wide; null: it is not there, or damaged.
draw::Bitmap* notesPicture(uint32_t id, int w) {
    const auto [it, fresh] = gNotesShownPictures.try_emplace(id);
    NotesPicture& p = it->second;
    if (fresh && appState().ed) {
        const ArchiveFile* f = appState().ed->archiveFile(notePictureFile(id));
        int iw = 0, ih = 0;
        std::vector<uint8_t> px;
        if (f && notePictureSize(f->data, iw, ih) && shellDecodeImage(f->data, iw, ih, px) && iw > 0 && ih > 0) {
            auto full = std::make_unique<draw::Bitmap>(iw, ih);
            for (size_t k = 0; k < size_t(iw) * size_t(ih); ++k) {
                const uint8_t* s = px.data() + 4 * k;
                const uint32_t a = s[3];
                full->pixels()[k] = a << 24 | (s[2] * a / 255) << 16 | (s[1] * a / 255) << 8 | (s[0] * a / 255);
            }
            p.sizes.push_back(std::move(full));
            while (p.sizes.back()->width() > 64 && p.sizes.back()->height() > 64) {  // (small on the screen: thin lines stay)
                const draw::Bitmap& b = *p.sizes.back();
                auto half = std::make_unique<draw::Bitmap>(b.width() / 2, b.height() / 2);
                for (int y = 0; y < half->height(); ++y)
                    for (int x = 0; x < half->width(); ++x) {
                        const uint32_t* s = b.pixels() + size_t(2 * y) * size_t(b.width()) + 2 * x;
                        uint32_t out = 0;
                        for (int shift = 0; shift < 32; shift += 8)
                            out |= ((s[0] >> shift & 255) + (s[1] >> shift & 255) + (s[b.width()] >> shift & 255) + (s[b.width() + 1] >> shift & 255) + 2) / 4 << shift;
                        half->pixels()[size_t(y) * size_t(half->width()) + size_t(x)] = out;
                    }
                p.sizes.push_back(std::move(half));
            }
        }
    }
    if (p.sizes.empty()) return nullptr;
    size_t k = 0;
    while (k + 1 < p.sizes.size() && p.sizes[k + 1]->width() >= w) ++k;
    return p.sizes[k].get();
}

// The open map's notes are in gNotes (after an undo, another tab, a map's files read). False: no map is open.
bool notesSync() {
    const AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) {
        if (gNotes.ed) notesStopEdit(), gNotes = {}, gNotesHidden = {}, gNotesShownPictures.clear(), notesPanelChanged();
        return false;
    }
    const Editor& ed = *app.ed;
    const bool same = gNotes.ed == &ed;
    if (same && gNotes.revision == ed.revision() && !gNotes.waiting) return true;
    if (!same) notesStopEdit(), gNotes = {}, gNotes.ed = &ed, gNotesHidden = {}, gNotesShownPictures.clear(), notesPanelChanged();
    if (gNotes.waiting = !ed.filesRead(); gNotes.waiting) return true;
    gNotes.revision = ed.revision();
    const ArchiveFile* file = ed.archiveFile(kMapNotesFile);
    if (file ? file->data == gNotes.raw : gNotes.raw.empty()) return true;
    // (an undo, or another person's edit of a shared map: the selected notes that are still there stay selected, and the
    // text being typed stays open. What is under way with the mouse goes on: a shared map's edits wait for it.)
    std::vector<uint32_t> ids, before;
    for (int i : gNotes.selected) ids.push_back(gNotes.notes.items[size_t(i)].id);
    for (int i : gNotes.before) before.push_back(gNotes.notes.items[size_t(i)].id);
    gNotes.raw = file ? file->data : Bytes{};
    gNotes.readable = !file || MapNotes::parse(file->data, gNotes.notes);
    if (!file || !gNotes.readable) gNotes.notes = {};
    gNotes.shown.clear(), gNotes.textUnder = -1;
    std::erase_if(gNotesShownPictures, [](const auto& p) { return p.second.sizes.empty(); });  // (it can be there now)
    gNotes.selected = notesPlaces(ids), gNotes.before = notesPlaces(before);
    if ((gNotes.held == NotesHeld::Move || gNotes.held == NotesHeld::Size) && gNotes.selected.empty()) gNotes.held = NotesHeld::None;
    if (gNotes.editing && gNotes.editIndex >= 0) {
        const std::vector<int> at = notesPlaces({gNotes.editId});
        gNotes.editIndex = at.empty() ? -1 : at.front();
    }
    notesPanelChanged();
    return true;
}
// The map's files are read now: its notes show (each frame until then).
bool notesWaiting() { return gNotes.waiting; }

// The notes can change now. (The files of a map that just opened: read first.)
bool notesReady() {
    if (!notesSync()) return false;
    if (gNotes.waiting) appState().ed->archiveFile(kMapNotesFile), notesSync();
    if (!gNotes.readable) setMessage(tr(L"Could not change the notes. A newer version of StarDraft 2 made them."));
    return gNotes.readable;
}

// gNotes.notes goes into the map, as one undo step. `join`: a change of the same kind right after the one before (a
// slider's drag, the arrow keys) is a part of its step.
void notesStore(const std::wstring& message, int join = 0) {
    static int lastJoin = 0;
    static uint64_t lastRevision = 0;
    static std::chrono::steady_clock::time_point lastAt{};
    AppState& app = appState();
    Editor& ed = *app.ed;
    const auto now = std::chrono::steady_clock::now();
    gNotes.notes.giveIds();
    gNotes.raw = gNotes.notes.items.empty() ? Bytes{} : gNotes.notes.serialize();
    // The pictures: the ones that the map does not have go in, the ones that no note uses go.
    std::vector<ArchiveFile> files;
    std::vector<std::string> gone;
    std::set<std::string> used;
    for (uint32_t id : notePictures(gNotes.notes.items)) {
        used.insert(notePictureFile(id));
        if (const auto p = gNotesPictures.find(id); p != gNotesPictures.end() && !ed.archiveFile(notePictureFile(id))) files.push_back({notePictureFile(id), p->second}), gNotesShownPictures.erase(id);
    }
    for (const ArchiveFile& f : ed.archiveFiles())
        if (isNotePictureFile(f.name) && !used.count(f.name)) gone.push_back(f.name);
    if (gNotes.raw.empty()) gone.push_back(kMapNotesFile);
    else files.push_back({kMapNotesFile, gNotes.raw});
    if (join && join == lastJoin && lastRevision == ed.revision() && now - lastAt < std::chrono::milliseconds(1200) && !gNotes.raw.empty())
        ed.amendLastStep(std::move(files), gone);
    else if (gNotes.raw.empty()) ed.removeArchiveFiles(gone);
    else ed.setArchiveFiles(std::move(files), gone);
    gNotes.revision = ed.revision(), gNotes.waiting = false;
    lastJoin = join, lastRevision = ed.revision(), lastAt = now;
    gNotes.shown.clear();
    if (!message.empty()) setMessage(message);
    app.dirty = true;
    notesPanelChanged();
    shellMenusChanged();
}
// What was done with `n` notes ("Moved 3 notes"): the text for one note, the text for more (with %d).
std::wstring notesSaid(const wchar_t* one, const wchar_t* many, size_t n) {
    wchar_t buf[128];
    std::swprintf(buf, 128, tr(n == 1 ? one : many), int(n));
    return buf;
}
void notesFull() { setMessage(notesSaid(L"A map has at most %d note", L"A map has at most %d notes", MapNotes::kMaxNotes)); }

// The notes as the map has them again (a gesture that stops changes nothing).
void notesRevert() {
    if (gNotes.raw.empty()) gNotes.notes = {};
    else MapNotes::parse(gNotes.raw, gNotes.notes);
    gNotes.shown.clear();
}

bool notesSelected(int i) { return std::find(gNotes.selected.begin(), gNotes.selected.end(), i) != gNotes.selected.end(); }

// The topmost note at the map point that is not hidden or locked, -1: none. The texts' boxes are the last paint's.
int notesAt(float x, float y, bool textOnly = false) {
    const double slack = 4 / std::max(0.05f, appState().zoom);
    for (int i = int(gNotes.notes.items.size()) - 1; i >= 0; --i) {
        const MapNote& n = gNotes.notes.items[size_t(i)];
        if (!notesFree(i)) continue;
        if (n.kind == MapNote::Kind::Text) {
            if (size_t(i) >= gNotes.shown.size()) continue;
            const NoteBox& b = gNotes.shown[size_t(i)].box;
            if (x >= b.left && x < b.right && y >= b.top && y < b.bottom) return i;
        } else if (!textOnly && noteHit(n, x, y, slack)) return i;
    }
    return -1;
}

MapNote notesNewStroke(MapNote::Points pts, bool closed, int fill) {
    MapNote n;
    n.color = uint32_t(gNotesStyle.color), n.width = std::clamp(gNotesStyle.width, 1, kNotesMaxWidth);
    n.pts = std::move(pts), n.closed = closed, n.fill = closed ? fill : 0;
    return n;
}
// The stroke under way with the tool (its points as they are). False: nothing to show yet.
bool notesPending(MapNote& out) {
    const int tool = currentTool(appState());
    const int fill = std::clamp(gNotesStyle.fill, 0, 100);
    if (tool == NPolygon) {
        if (gNotes.corners.empty()) return false;
        MapNote::Points pts = gNotes.corners;
        if (const std::pair<int, int> next{int(gNotes.toX), int(gNotes.toY)}; next != pts.back()) pts.push_back(next);
        const bool closed = pts.size() > 2;
        out = notesNewStroke(std::move(pts), closed, fill);
        return true;
    }
    if (gNotes.held != NotesHeld::Draw || gNotes.points.empty()) return false;
    if (notesBoxTool(tool)) {
        MapNote::Points box = shapeBoxPoints(notesTerrainTool(tool), gNotes.points);
        if (box.empty()) return false;
        out = notesNewStroke(std::move(box), true, notesFillTool(tool) ? std::max(5, fill) : 0);
        return true;
    }
    const bool closed = tool == NContour && gNotes.points.size() > 2;
    out = notesNewStroke(gNotes.points, closed, fill);
    return true;
}
// The stroke and its copies by the symmetry, each once.
std::vector<MapNote> notesCopies(const MapNote& n) {
    std::vector<MapNote> out;
    for (auto& shape : appState().ed->symmetricShapes(n.pts)) {
        MapNote copy = n;
        copy.pts = std::move(shape.pts);
        const MapNote::Points back(copy.pts.rbegin(), copy.pts.rend());
        if (std::none_of(out.begin(), out.end(), [&](const MapNote& o) { return o.pts == copy.pts || o.pts == back; })) out.push_back(std::move(copy));
    }
    return out;
}
// A note goes on top of the others.
void notesAppend(MapNote n) {
    std::vector<MapNote>& items = gNotes.notes.items;
    n.level = items.empty() ? 0 : items.back().level;
    items.push_back(std::move(n));
}
void notesAddStroke(MapNote n, const wchar_t* message) {
    if (gNotes.notes.items.size() + 64 > MapNotes::kMaxNotes) return notesFull();
    if (n.pts.size() > MapNotes::kMaxPoints) n.pts.resize(MapNotes::kMaxPoints);
    for (MapNote& c : notesCopies(n)) notesAppend(std::move(c));
    gNotes.selected.clear();
    notesStore(tr(message));
}

// The eraser at a map point, and at its symmetric places (texts: only under the mouse; hidden or locked notes and images: never).
void notesEraseAt(float x, float y) {
    const double r = std::clamp(gNotesStyle.eraser, 1, kNotesMaxEraser) / 2.0;
    std::vector<std::pair<int, int>> places = appState().ed->symmetricPoints(int(x), int(y));
    if (places.empty()) places.push_back({int(x), int(y)});
    std::vector<MapNote>& items = gNotes.notes.items;
    std::vector<MapNote> kept;
    bool any = false;
    for (size_t i = 0; i < items.size(); ++i) {
        if (!notesFree(int(i))) {
            kept.push_back(items[i]);
            continue;
        }
        if (items[i].kind == MapNote::Kind::Text) {
            const NoteBox b = i < gNotes.shown.size() ? gNotes.shown[i].box : NoteBox{items[i].x, items[i].y, items[i].x, items[i].y};
            const double dx = x - std::clamp(double(x), double(b.left), double(std::max(b.left, b.right))), dy = y - std::clamp(double(y), double(b.top), double(std::max(b.top, b.bottom)));
            if (dx * dx + dy * dy <= r * r) any = true;
            else kept.push_back(items[i]);
            continue;
        }
        std::vector<MapNote> pieces{items[i]};
        for (const auto& [px, py] : places) {
            std::vector<MapNote> next;
            for (MapNote& p : pieces) {
                if (auto left = eraseNote(p, px, py, r)) {
                    any = true;
                    next.insert(next.end(), std::make_move_iterator(left->begin()), std::make_move_iterator(left->end()));
                } else next.push_back(std::move(p));
            }
            pieces = std::move(next);
        }
        kept.insert(kept.end(), std::make_move_iterator(pieces.begin()), std::make_move_iterator(pieces.end()));
    }
    if (!any) return;
    items = std::move(kept);
    gNotes.changed = true, gNotes.shown.clear();
}

// --- Texts ----------------------------------------------------------------------------------------------------------
MapNote notesNewText(int x, int y) {
    MapNote n;
    n.kind = MapNote::Kind::Text;
    n.color = uint32_t(gNotesStyle.color), n.size = std::clamp(gNotesStyle.textSize, MapNotes::kMinText, kNotesMaxText);
    n.background = gNotesStyle.background, n.shadow = gNotesStyle.shadow;
    n.x = x, n.y = y;
    return n;
}
// The letters' color: on a card, black or white, whichever reads better.
uint32_t notesInk(const MapNote& n) {
    if (!n.background) return n.color;
    const int light = int(n.color >> 16 & 255) * 299 + int(n.color >> 8 & 255) * 587 + int(n.color & 255) * 114;
    return light > 128000 ? 0x141414 : 0xFFFFFF;
}
int notesCardPad(int size) { return std::max(3, size / 3); }
std::vector<std::wstring> notesLines(const std::string& text) {
    std::vector<std::wstring> out(1);
    for (const wchar_t ch : widen(text)) {
        if (ch == L'\n') out.emplace_back();
        else if (ch != L'\r') out.back() += ch;
    }
    return out;
}
void notesEdit(int index, MapNote draft) {
    gNotes.editing = true, gNotes.editIndex = index, gNotes.editId = index < 0 ? 0 : draft.id, gNotes.draft = std::move(draft);
    gNotes.selected.clear();
    appState().dirty = true;
    notesPanelChanged();
    shellNotesEdit(true);
}
// The text of the field goes on the map (an empty one: no note).
void notesEditDone(const std::wstring& typed) {
    if (!gNotes.editing) return;
    const int index = gNotes.editIndex;
    MapNote n = gNotes.draft;
    n.text = narrow(typed);
    n.text.erase(std::remove(n.text.begin(), n.text.end(), '\r'), n.text.end());
    const bool blank = n.text.find_first_not_of(" \t\n") == std::string::npos;
    notesStopEdit();
    appState().dirty = true;
    notesPanelChanged();
    if (!notesReady()) return;
    std::vector<MapNote>& items = gNotes.notes.items;
    if (index >= int(items.size()) || (index < 0 && blank)) return;
    if (index >= 0 && items[size_t(index)] == n) return void(gNotes.selected = {index});
    if (blank) {
        items.erase(items.begin() + index);
        return notesStore(tr(L"Deleted the text"));
    }
    if (index < 0) notesAppend(std::move(n));
    else items[size_t(index)] = std::move(n);
    gNotes.selected = {index < 0 ? int(items.size()) - 1 : index};
    notesStore(tr(index < 0 ? L"Added the text" : L"Changed the text"));
}

// --- Images --------------------------------------------------------------------------------------------------------------
// The image's size changes with the mouse: its place in notes.items when it is the only selected note, else -1.
int notesSizable() {
    if (gNotes.selected.size() != 1 || !notesToolOn() || currentTool(appState()) != NSelect) return -1;
    const int i = gNotes.selected.front();
    const MapNote& n = gNotes.notes.items[size_t(i)];
    return n.kind == MapNote::Kind::Image && !n.locked ? i : -1;
}
std::pair<int, int> notesCorner(const MapNote& n, int k) { return {k == 1 || k == 2 ? n.x + n.w : n.x, k >= 2 ? n.y + n.h : n.y}; }
// The corner of the selected image at the map point, -1: none.
int notesCornerAt(float x, float y) {
    const int i = notesSizable();
    if (i < 0) return -1;
    const float reach = float(scale(8)) / std::max(0.01f, appState().zoom);
    for (int k = 0; k < 4; ++k)
        if (const auto [cx, cy] = notesCorner(gNotes.notes.items[size_t(i)], k); std::abs(x - float(cx)) <= reach && std::abs(y - float(cy)) <= reach) return k;
    return -1;
}
// `n` with its corner `k` at the map point; the corner across stays. `free`: its proportions can change.
MapNote notesSizedTo(MapNote n, int k, float x, float y, bool free) {
    const auto [ax, ay] = notesCorner(n, (k + 2) % 4);
    const auto [px, py] = notesCorner(n, k);
    constexpr double kLeast = 8, kMost = 1 << 14;
    double fx = (x - ax) / double(px - ax), fy = (y - ay) / double(py - ay);  // (how many times as large; behind the other corner: the least)
    if (!free) fx = fy = std::clamp(std::max(fx, fy), kLeast / std::min(n.w, n.h), std::max(1.0, kMost / std::max(n.w, n.h)));
    const int w = int(std::lround(std::clamp(n.w * fx, kLeast, kMost))), h = int(std::lround(std::clamp(n.h * fy, kLeast, kMost)));
    n.x = px < ax ? ax - w : ax, n.y = py < ay ? ay - h : ay, n.w = w, n.h = h;
    return n;
}
// As large as the map takes with these proportions, in its middle.
void notesFitImage(MapNote& n) {
    const Editor& ed = *appState().ed;
    const double w = ed.width() * 32.0, h = ed.height() * 32.0, by = std::min(w / n.w, h / n.h);
    n.w = std::max(1, int(std::lround(n.w * by))), n.h = std::max(1, int(std::lround(n.h * by)));
    n.x = int(w - n.w) / 2, n.y = int(h - n.h) / 2;
}
void enterSelection();  // (core/map_input.inc)
bool inSelection();
// A picture file as a note under the others, over the whole map: to draw or build after it.
void notesAddImage(const fs::path& path) {
    if (path.empty() || !notesReady()) return;
    if (gNotes.notes.items.size() >= MapNotes::kMaxNotes) return notesFull();
    const auto refuse = [&](const wchar_t* why) {  // (an error: it opens the Log)
        const std::wstring m = std::wstring(tr(L"Could not add the image. ")) + tr(why);
        appState().message = m;
        shellLogError(m);
    };
    std::error_code ec;
    constexpr uintmax_t kMostBytes = 64 << 20;
    if (const uintmax_t size = fs::file_size(path, ec); ec || size > kMostBytes) return refuse(ec ? L"StarDraft 2 cannot read the file." : L"The file is too large.");
    std::ifstream in(path, std::ios::binary);
    const std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    int w = 0, h = 0;
    if (!shellImageSize(file, w, h) || w <= 0 || h <= 0) return refuse(L"Use a PNG, JPEG, BMP or GIF file.");
    if (int64_t(w) * h > 100'000'000) return refuse(L"The image is too large.");
    std::vector<uint8_t> px;
    Bytes picture;
    if (!shellDecodeImage(file, w, h, px) || !makeNotePicture(px.data(), w, h, picture)) return refuse(L"StarDraft 2 cannot read the file.");
    MapNote n;
    n.kind = MapNote::Kind::Image;
    n.picture = notePictureId(picture), n.w = w, n.h = h, n.transparency = std::clamp(gNotesStyle.transparency, 0, 90);
    n.name = narrow(path.stem().wstring());
    while (n.name.size() > MapNotes::kMaxName) {  // (whole letters)
        while ((uint8_t(n.name.back()) & 0xC0) == 0x80) n.name.pop_back();
        n.name.pop_back();
    }
    notesFitImage(n);
    gNotesPictures[n.picture] = std::move(picture);
    if (!inSelection()) enterSelection();  // (it is selected: a drag moves it)
    notesAppend(std::move(n));
    gNotes.notes.reorder({int(gNotes.notes.items.size()) - 1}, 0);
    gNotes.selected = {0};
    notesStore(tr(L"Added the image"));
}

// --- The mouse --------------------------------------------------------------------------------------------------------
bool notesPolygonClose();  // (below)
std::pair<int, int> notesPoint(float x, float y) { return {int(std::floor(x)), int(std::floor(y))}; }
void notesDown(AppState& app, float x, float y, unsigned mods) {
    if (!notesReady()) return;
    const int tool = currentTool(app);
    const bool shift = (mods & draw::kShift) != 0;
    const std::pair<int, int> p = notesPoint(x, y);
    app.dirty = true;
    gNotes.moved = gNotes.changed = false, gNotes.textUnder = -1;
    gNotes.fromX = gNotes.toX = x, gNotes.fromY = gNotes.toY = y;
    if (tool == NPolygon) {
        std::pair<int, int> q = p;
        if (!gNotes.corners.empty()) {
            const auto [fx, fy] = gNotes.corners.front();
            if (gNotes.corners.size() > 2 && std::hypot(float(fx) - x, float(fy) - y) * app.zoom < 8) return void(notesPolygonClose());
            if (shift) q = shapeSnap(gNotes.corners.back(), p);
        } else setMessage(tr(L"Polygon: click to add points. Double-click to close the polygon."));
        if (gNotes.corners.empty() || gNotes.corners.back() != q) gNotes.corners.push_back(q);
        gNotes.toX = float(q.first), gNotes.toY = float(q.second);
        return;
    }
    if (tool == NErase) {
        gNotes.held = NotesHeld::Erase, app.drag = Drag::Notes;
        return notesEraseAt(x, y);
    }
    if (const int k = notesCornerAt(x, y); k >= 0) {
        gNotes.corner = k, gNotes.sized = gNotes.notes.items[size_t(gNotes.selected.front())];
        gNotes.held = NotesHeld::Size, app.drag = Drag::Notes;
        return;
    }
    if (tool == NSelect || tool == NText) {
        const int hit = notesAt(x, y, tool == NText);
        if (tool == NText && hit < 0) {
            // (zoomed out, a new text is as large as it takes to read it here; the line's middle is at the mouse)
            MapNote n = notesNewText(p.first, p.second);
            n.size = std::max(n.size, std::min(kNotesMaxText, int(std::ceil(float(scale(13)) / std::max(0.01f, app.zoom)))));
            n.y -= n.size / 2;
            return notesEdit(-1, std::move(n));
        }
        if (hit < 0) {
            gNotes.before = shift ? gNotes.selected : std::vector<int>{};
            gNotes.selected = gNotes.before, gNotes.held = NotesHeld::Box;
        } else {
            if (shift && notesSelected(hit)) {
                std::erase(gNotes.selected, hit);
                return notesPanelChanged();
            }
            if (!notesSelected(hit)) {
                if (!shift) gNotes.selected.clear();
                gNotes.selected.push_back(hit);
            }
            gNotes.held = NotesHeld::Move;
            if (tool == NText) gNotes.textUnder = hit;
        }
        app.drag = Drag::Notes;
        return notesPanelChanged();
    }
    gNotes.held = NotesHeld::Draw, app.drag = Drag::Notes;
    gNotes.points = {p};
    if (tool == NLine || notesBoxTool(tool)) gNotes.points.push_back(p);
}
void notesMove(AppState& app, float x, float y, unsigned mods) {
    if (!notesToolOn()) return;
    app.dirty = true;  // (the brush's circle and the polygon's next side follow the mouse)
    const int tool = currentTool(app);
    const bool shift = (mods & draw::kShift) != 0;
    const std::pair<int, int> p = notesPoint(x, y);
    if (tool == NPolygon && !gNotes.corners.empty()) {
        const std::pair<int, int> q = shift ? shapeSnap(gNotes.corners.back(), p) : p;
        gNotes.toX = float(q.first), gNotes.toY = float(q.second);
        return;
    }
    switch (gNotes.held) {
    case NotesHeld::None: return;
    case NotesHeld::Draw:
        if (tool == NLine) gNotes.points.back() = shift ? shapeSnap(gNotes.points.front(), p) : p;
        else if (notesBoxTool(tool)) gNotes.points.back() = shift ? shapeSquare(gNotes.points.front(), p, notesTerrainTool(tool)) : p;
        else if (const auto& q = gNotes.points.back(); std::hypot(float(p.first - q.first), float(p.second - q.second)) * app.zoom >= 2 && q != p)
            gNotes.points.push_back(p);
        return;
    case NotesHeld::Erase: {  // (the way from the last place too)
        const float step = std::max(1.0f, float(gNotesStyle.eraser) / 4), len = std::hypot(x - gNotes.toX, y - gNotes.toY);
        const int n = std::clamp(int(len / step), 1, 200);
        for (int k = 1; k <= n; ++k) notesEraseAt(gNotes.toX + (x - gNotes.toX) * k / n, gNotes.toY + (y - gNotes.toY) * k / n);
        gNotes.toX = x, gNotes.toY = y;
        return;
    }
    case NotesHeld::Box: {
        gNotes.toX = x, gNotes.toY = y;
        const float l = std::min(gNotes.fromX, x), r = std::max(gNotes.fromX, x), t = std::min(gNotes.fromY, y), b = std::max(gNotes.fromY, y);
        gNotes.selected = gNotes.before;
        for (int i = 0; i < int(gNotes.notes.items.size()); ++i) {  // (a note whose box is in it, or a point of its line)
            const MapNote& n = gNotes.notes.items[size_t(i)];
            if (!notesFree(i)) continue;
            const NoteBox box = size_t(i) < gNotes.shown.size() ? gNotes.shown[size_t(i)].box : noteBox(n);
            const bool in = n.kind == MapNote::Kind::Text ? box.right > l && box.left < r && box.bottom > t && box.top < b
                                                          : (box.left >= l && box.right <= r && box.top >= t && box.bottom <= b) ||
                                                                std::any_of(n.pts.begin(), n.pts.end(), [&](const auto& q) { return q.first >= l && q.first <= r && q.second >= t && q.second <= b; });
            if (in && !notesSelected(i)) gNotes.selected.push_back(i);
        }
        return;
    }
    case NotesHeld::Size:
        if (const int i = notesSizable(); i >= 0) gNotes.sized = notesSizedTo(gNotes.notes.items[size_t(i)], gNotes.corner, x, y, shift), gNotes.moved = true;
        return;
    case NotesHeld::Move:
        gNotes.toX = x, gNotes.toY = y;
        if (std::hypot(x - gNotes.fromX, y - gNotes.fromY) * app.zoom > 3) gNotes.moved = true;
        return;
    }
}
// How far the selected notes are from their places while a drag moves them (map pixels).
std::pair<int, int> notesOffset() {
    if (gNotes.held != NotesHeld::Move || !gNotes.moved) return {0, 0};
    return {int(std::lround(gNotes.toX - gNotes.fromX)), int(std::lround(gNotes.toY - gNotes.fromY))};
}
// A command that moves or deletes: false when each selected note is locked (the message says it).
bool notesUnlocked() {
    if (gNotes.selected.empty()) return false;
    for (int i : gNotes.selected)
        if (!gNotes.notes.items[size_t(i)].locked) return true;
    setMessage(tr(gNotes.selected.size() == 1 ? L"The note is locked" : L"The notes are locked"));
    return false;
}
void notesMoveSelected(int dx, int dy, int join = 0) {
    if ((!dx && !dy) || !notesUnlocked()) return;
    size_t count = 0;
    for (int i : gNotes.selected)
        if (MapNote& n = gNotes.notes.items[size_t(i)]; !n.locked) moveNote(n, dx, dy), ++count;
    notesStore(notesSaid(L"Moved %d note", L"Moved %d notes", count), join);
}
void notesUp(AppState& app) {
    app.drag = Drag::None, app.dirty = true;
    const NotesHeld held = std::exchange(gNotes.held, NotesHeld::None);
    if (!notesToolOn()) return;
    const int tool = currentTool(app);
    if (held == NotesHeld::Draw) {
        gNotes.held = held;
        MapNote n;
        const bool any = notesPending(n);
        gNotes.held = NotesHeld::None, gNotes.points.clear();
        if (!any || (tool == NContour && n.pts.size() < 3)) return;
        if (tool == NBrush || tool == NContour) n.pts = simplifyLine(n.pts, std::clamp(0.7 / std::max(0.05f, app.zoom), 0.6, 6.0));
        if (tool == NLine && n.pts.size() == 2 && n.pts[0] == n.pts[1]) n.pts.pop_back();  // (a click: a dot)
        notesAddStroke(std::move(n), tool == NBrush || tool == NLine ? L"Added the line" : L"Added the shape");
    } else if (held == NotesHeld::Erase) {
        if (gNotes.changed) gNotes.selected.clear(), notesStore(tr(L"Deleted the notes under the brush"));
    } else if (held == NotesHeld::Move) {
        gNotes.held = held;
        const auto [dx, dy] = notesOffset();
        gNotes.held = NotesHeld::None;
        if (gNotes.moved) notesMoveSelected(dx, dy);
        else if (const int i = gNotes.textUnder; i >= 0 && i < int(gNotes.notes.items.size())) notesEdit(i, gNotes.notes.items[size_t(i)]);
    } else if (held == NotesHeld::Size) {
        if (const int i = notesSizable(); i >= 0 && gNotes.moved)
            if (MapNote& n = gNotes.notes.items[size_t(i)]; !(n == gNotes.sized)) n = gNotes.sized, notesStore(tr(L"Changed the image size"));
    } else if (held == NotesHeld::Box) {
        if (!gNotes.selected.empty()) setMessage(notesSaid(L"Selected %d note", L"Selected %d notes", gNotes.selected.size()));
        notesPanelChanged();
    }
}
// Polygon: closed, with the corners so far (three at least). True: a polygon was under way.
bool notesPolygonClose() {
    if (!notesToolOn() || gNotes.corners.empty()) return false;
    MapNote::Points pts = std::move(gNotes.corners);
    gNotes.corners.clear();
    appState().dirty = true;
    if (pts.size() < 3) return setMessage(tr(L"A polygon has at least 3 points")), true;
    notesAddStroke(notesNewStroke(std::move(pts), true, std::clamp(gNotesStyle.fill, 0, 100)), L"Added the shape");
    return true;
}
// A double click: a polygon closes, a text opens to type in it.
bool notesDoubleClick(float x, float y) {
    if (!notesToolOn()) return false;
    if (notesPolygonClose()) return true;
    if (currentTool(appState()) != NSelect || !notesReady()) return false;
    const int hit = notesAt(x, y);
    if (hit < 0 || gNotes.notes.items[size_t(hit)].kind != MapNote::Kind::Text) return false;
    notesEdit(hit, gNotes.notes.items[size_t(hit)]);
    return true;
}
// A right click: a polygon's last corner goes.
bool notesRight() {
    if (!notesToolOn() || gNotes.corners.empty()) return false;
    gNotes.corners.pop_back();
    appState().dirty = true;
    return true;
}
bool notesEnter() {  // closes a polygon, or opens the selected text
    if (!notesToolOn()) return false;
    if (notesPolygonClose()) return true;
    if (gNotes.selected.size() != 1 || !notesReady()) return false;
    const int i = gNotes.selected.front();
    if (gNotes.notes.items[size_t(i)].kind != MapNote::Kind::Text) return false;
    notesEdit(i, gNotes.notes.items[size_t(i)]);
    return true;
}
// Esc, or the tool or the mode changes: what is under way stops, with no change to the map. False: nothing was.
bool notesCancel() {
    const bool held = gNotes.held != NotesHeld::None;
    if (!held && gNotes.corners.empty()) return false;
    if (gNotes.held == NotesHeld::Erase) notesRevert();
    if (gNotes.held == NotesHeld::Box) gNotes.selected = gNotes.before;
    gNotes.held = NotesHeld::None, gNotes.points.clear(), gNotes.corners.clear();
    if (appState().drag == Drag::Notes) appState().drag = Drag::None;
    appState().dirty = true;
    return true;
}
bool notesDeselect() {
    if (gNotes.selected.empty()) return false;
    gNotes.selected.clear();
    appState().dirty = true;
    notesPanelChanged();
    return true;
}

// --- The commands: Delete, Cut, Copy, Paste, Duplicate, Select all, the arrows, the thickness, the list's --------------------
std::vector<MapNote> notesPicked() {
    std::vector<int> order = gNotes.selected;
    std::sort(order.begin(), order.end());
    std::vector<MapNote> out;
    for (int i : order) out.push_back(gNotes.notes.items[size_t(i)]);
    return out;
}
void notesDelete(const wchar_t* one = L"Deleted %d note", const wchar_t* many = L"Deleted %d notes") {
    if (gNotes.selected.empty() || !notesReady() || !notesUnlocked()) return;
    std::vector<MapNote> kept;
    for (int i = 0; i < int(gNotes.notes.items.size()); ++i)
        if (MapNote& n = gNotes.notes.items[size_t(i)]; !notesSelected(i) || n.locked) kept.push_back(std::move(n));
    const size_t n = gNotes.notes.items.size() - kept.size();
    gNotes.notes.items = std::move(kept), gNotes.selected.clear();
    notesStore(notesSaid(one, many, n));
}
// Copies go on the map and are selected. (cx, cy): the middle of them; none: 32 pixels right and down.
void notesPut(std::vector<MapNote> add, const std::pair<int, int>* middle, const wchar_t* one, const wchar_t* many) {
    if (add.empty() || !notesReady()) return;
    if (gNotes.notes.items.size() + add.size() > MapNotes::kMaxNotes) return notesFull();
    int dx = 32, dy = 32;
    if (middle) {
        NoteBox all = noteBox(add.front());
        for (const MapNote& n : add) {
            const NoteBox b = noteBox(n);
            all = {std::min(all.left, b.left), std::min(all.top, b.top), std::max(all.right, b.right), std::max(all.bottom, b.bottom)};
        }
        dx = middle->first - (all.left + all.right) / 2, dy = middle->second - (all.top + all.bottom) / 2;
    }
    gNotes.selected.clear();
    for (MapNote& n : add) {
        moveNote(n, dx, dy);
        n.locked = false;
        gNotes.selected.push_back(int(gNotes.notes.items.size()));
        notesAppend(std::move(n));
    }
    notesStore(notesSaid(one, many, gNotes.selected.size()));
}
// The selected notes go to where the note at `to` is (notes.items.size(): on top of all).
void notesReorder(size_t to, const wchar_t* message) {
    if (gNotes.selected.empty() || !notesReady()) return;
    gNotes.notes.giveIds();
    std::vector<uint32_t> ids;
    for (int i : gNotes.selected) ids.push_back(gNotes.notes.items[size_t(i)].id);
    const auto order = [] {
        std::vector<uint32_t> out;
        for (const MapNote& n : gNotes.notes.items) out.push_back(n.id);
        return out;
    };
    const std::vector<uint32_t> was = order();
    MapNotes next = gNotes.notes;
    next.reorder(gNotes.selected, to);
    std::swap(gNotes.notes, next);
    if (order() == was) return void(std::swap(gNotes.notes, next));
    gNotes.selected = notesPlaces(ids);
    notesStore(tr(message));
}
// A note in the list: its name, else its text's first line, else what it is.
std::wstring notesLabel(const MapNote& n) {
    if (!n.name.empty()) return widen(n.name);
    if (n.kind == MapNote::Kind::Image) return tr(L"Image");
    if (n.kind == MapNote::Kind::Stroke) return tr(n.closed ? L"Shape" : L"Line");
    for (const std::wstring& line : notesLines(n.text))
        if (line.find_first_not_of(L" \t") != std::wstring::npos) return line;
    return tr(L"Text");
}
void notesRename(int i) {
    if (!notesReady() || i < 0 || i >= int(gNotes.notes.items.size())) return;
    const uint32_t id = gNotes.notes.items[size_t(i)].id;
    const Editor* ed = gNotes.ed;
    std::wstring name = notesLabel(gNotes.notes.items[size_t(i)]);
    const std::wstring was = name;
    if (!shellPromptText(tr(L"Rename note"), name) || name == was || !notesReady() || gNotes.ed != ed) return;
    const std::vector<int> at = notesPlaces({id});  // (another person's edit of a shared map can come while the box is open)
    if (at.empty()) return;
    std::string to = narrow(name.substr(0, MapNotes::kMaxName / 4));  // (a letter: at most 4 bytes; an empty name: what it is)
    gNotes.notes.items[size_t(at.front())].name = std::move(to);
    notesStore(tr(L"Renamed the note"));
}
void notesHide(const std::vector<int>& which, bool hide) {
    if (!gNotes.ed || which.empty()) return;
    std::set<uint32_t>& ids = notesHiddenIds();
    for (int i : which)
        if (const uint32_t id = gNotes.notes.items[size_t(i)].id; hide) ids.insert(id);
        else ids.erase(id);
    std::vector<std::string> list;
    for (uint32_t id : ids)
        if (!notesPlaces({id}).empty()) list.push_back(std::to_string(id));  // (a deleted note's: not kept)
    appState().ed->setMapValue("HiddenNotes", list.empty() ? std::nullopt : std::optional<stardraft::Settings::Value>(list), false);
    if (hide) std::erase_if(gNotes.selected, [&](int i) { return std::find(which.begin(), which.end(), i) != which.end(); });  // (a selected one shows)
    gNotes.revision = appState().ed->revision();
    setMessage(hide ? notesSaid(L"Hid %d note", L"Hid %d notes", which.size()) : notesSaid(L"Showed %d note", L"Showed %d notes", which.size()));
    appState().dirty = true;
    notesPanelChanged();
}
void notesLock(const std::vector<int>& which, bool lock) {
    if (which.empty() || !notesReady()) return;
    for (int i : which) gNotes.notes.items[size_t(i)].locked = lock;
    notesStore(lock ? notesSaid(L"Locked %d note", L"Locked %d notes", which.size()) : notesSaid(L"Unlocked %d note", L"Unlocked %d notes", which.size()));
}
void notesFit() {
    const int i = gNotes.selected.size() == 1 ? gNotes.selected.front() : -1;
    if (i < 0 || !notesUnlocked() || !notesReady()) return;
    MapNote& n = gNotes.notes.items[size_t(i)];
    const MapNote was = n;
    notesFitImage(n);
    if (!(n == was)) notesStore(tr(L"Changed the image size"));
}

// What the menu of the map and of the list have for the notes besides the Edit menu's.
enum class NotesDo { AddImage, Rename, Hide, Lock, Front, Back, Fit, Last = Fit };
void notesMenuItems(MenuModel& m) {
    const bool none = gNotes.selected.empty() || !gLayers.notes, one = !none && gNotes.selected.size() == 1;
    const auto item = [&](NotesDo what, const wchar_t* label, bool gray) { m.push_back(menuItem(ID_NOTES_CMD + int(what), label, {}, gray)); };
    const MapNote* first = none ? nullptr : &gNotes.notes.items[size_t(gNotes.selected.front())];
    item(NotesDo::Rename, L"Rename\x2026", !one);
    item(NotesDo::Hide, first && notesHidden(gNotes.selected.front()) ? L"Show" : L"Hide", none);
    item(NotesDo::Lock, first && first->locked ? L"Unlock" : L"Lock", none);
    item(NotesDo::Front, L"Bring to front", none), item(NotesDo::Back, L"Send to back", none);
    if (one && first->kind == MapNote::Kind::Image) item(NotesDo::Fit, L"Fit to map", first->locked);
    m.push_back(menuSeparator());
    item(NotesDo::AddImage, L"Add image\x2026", !gLayers.notes);
}
void notesDo(NotesDo what) {
    if (!notesSync()) return;
    const std::vector<int> all = gNotes.selected;
    switch (what) {
    case NotesDo::AddImage: {
        ShellFilePick d;
        d.title = tr(L"Select image");
        d.filters = {{L"Images (*.png;*.bmp;*.gif;*.jpg;*.jpeg)", L"*.png;*.bmp;*.gif;*.jpg;*.jpeg"}, {L"All files", L"*.*"}};
        const Editor* ed = gNotes.ed;
        const fs::path file = shellPickFile(d);
        if (file.empty()) break;  // (cancelled; a dialog that failed said so)
        if (notesSync() && gNotes.ed == ed) notesAddImage(file);
        else shellLogError(std::wstring(tr(L"Could not add the image. ")) + tr(L"The map is not open now."));
        break;
    }
    case NotesDo::Rename:
        if (all.size() == 1) notesRename(all.front());
        break;
    case NotesDo::Hide:
        if (!all.empty()) notesHide(all, !notesHidden(all.front()));
        break;
    case NotesDo::Lock:
        if (!all.empty()) notesLock(all, !gNotes.notes.items[size_t(all.front())].locked);
        break;
    case NotesDo::Front: notesReorder(gNotes.notes.items.size(), L"Brought to the front"); break;
    case NotesDo::Back: notesReorder(0, L"Sent to the back"); break;
    case NotesDo::Fit: notesFit(); break;
    }
}
bool notesCommand(int id) {
    AppState& app = appState();
    if (app.mode != Mode::Notes || (id != ID_EDIT_DELETE && id != ID_EDIT_CUT && id != ID_EDIT_COPY && id != ID_EDIT_PASTE && id != ID_EDIT_DUPLICATE && id != ID_EDIT_SELECTALL && id != ID_EDIT_RENAME))
        return false;
    if (!notesToolOn() || gNotes.held != NotesHeld::None || !notesSync()) return true;
    if (modeLayerHidden()) return modeLayerHiddenMessage(), true;
    switch (id) {
    case ID_EDIT_DELETE: notesDelete(); break;
    case ID_EDIT_CUT:
    case ID_EDIT_COPY:
        if (gNotes.selected.empty()) return setMessage(tr(L"Select the notes to copy first")), true;
        gNotesClip = notesPicked();
        gNotesPictures.clear();
        for (uint32_t p : notePictures(gNotesClip))
            if (const ArchiveFile* f = app.ed->archiveFile(notePictureFile(p))) gNotesPictures[p] = f->data;
        if (id == ID_EDIT_CUT) notesDelete(L"Cut %d note", L"Cut %d notes");
        else setMessage(notesSaid(L"Copied %d note", L"Copied %d notes", gNotesClip.size()));
        break;
    case ID_EDIT_PASTE: {
        std::pair<int, int> at;
        if (app.mouseIn) {
            float x = 0, y = 0;
            toWorld(app.mouseX, app.mouseY, x, y);
            at = notesPoint(x, y);
        }
        if (!inSelection() && !gNotesClip.empty()) enterSelection();  // (the pasted notes are selected: a drag moves them)
        notesPut(gNotesClip, app.mouseIn ? &at : nullptr, L"Pasted %d note", L"Pasted %d notes");
        break;
    }
    case ID_EDIT_DUPLICATE: notesPut(notesPicked(), nullptr, L"Duplicated %d note", L"Duplicated %d notes"); break;
    case ID_EDIT_RENAME:  // (a text: what it says)
        if (!notesEnter() && gNotes.selected.size() == 1) notesRename(gNotes.selected.front());
        break;
    case ID_EDIT_SELECTALL:
        if (!inSelection()) enterSelection();
        gNotes.selected.clear();
        for (int i = 0; i < int(gNotes.notes.items.size()); ++i)
            if (notesFree(i)) gNotes.selected.push_back(i);
        setMessage(notesSaid(L"Selected %d note", L"Selected %d notes", gNotes.selected.size()));
        app.dirty = true;
        notesPanelChanged();
        break;
    }
    return true;
}
// The look changes: for the next note, and for the selected ones (one undo step for a slider's drag). `value`: the color
// (0xRRGGBB), the size, the percent, or 0 and 1.
void notesSetStyle(NotesPart part, int value) {
    NotesStyle& s = gNotesStyle;
    const bool erasing = currentTool(appState()) == NErase;
    switch (part) {
    case NotesPart::Color: s.color = value & 0xFFFFFF; break;
    case NotesPart::Width: (erasing ? s.eraser : s.width) = std::clamp(value, 1, erasing ? kNotesMaxEraser : kNotesMaxWidth); break;
    case NotesPart::Fill: s.fill = std::clamp(value, 0, 100); break;
    case NotesPart::TextSize: s.textSize = std::clamp(value, MapNotes::kMinText, kNotesMaxText); break;
    case NotesPart::Background: s.background = value != 0; break;
    case NotesPart::Shadow: s.shadow = value != 0; break;
    case NotesPart::Transparency: s.transparency = std::clamp(value, 0, 100); break;
    }
    shellSettingsChanged();
    appState().dirty = true;
    const auto apply = [&](MapNote& n) {
        const bool text = n.kind == MapNote::Kind::Text;
        if (n.kind == MapNote::Kind::Image) {
            if (part == NotesPart::Transparency) n.transparency = s.transparency;
        } else if (part == NotesPart::Color) n.color = uint32_t(s.color);
        else if (part == NotesPart::Width && !text) n.width = s.width;
        else if (part == NotesPart::Fill && n.closed) n.fill = s.fill;
        else if (part == NotesPart::TextSize && text) n.size = s.textSize;
        else if (part == NotesPart::Background && text) n.background = s.background;
        else if (part == NotesPart::Shadow && text) n.shadow = s.shadow;
    };
    if (gNotes.editing) apply(gNotes.draft);  // (the text being typed: stored when it is done)
    else if (!erasing && notesToolOn() && !gNotes.selected.empty() && notesSync() && gNotes.readable) {
        bool any = false;
        for (int i : gNotes.selected) {
            MapNote& n = gNotes.notes.items[size_t(i)];
            const MapNote was = n;
            apply(n);
            any = any || !(n == was);
        }
        if (any) notesStore(notesSaid(L"Changed %d note", L"Changed %d notes", gNotes.selected.size()), 1 + int(part));
    }
    notesPanelChanged();
}
// Alt+wheel: the thickness, the eraser's size or the text's size a step up or down. False: the tool has none.
bool notesWheel(bool up) {
    if (!notesToolOn()) return false;
    const int tool = currentTool(appState());
    if (tool == NSelect) return false;
    int& v = tool == NErase ? gNotesStyle.eraser : tool == NText ? gNotesStyle.textSize : gNotesStyle.width;
    const int step = v < 12 || (v == 12 && !up) ? 1 : v < 40 || (v == 40 && !up) ? 4 : 8;
    notesSetStyle(tool == NText ? NotesPart::TextSize : NotesPart::Width, v + (up ? step : -step));
    setMessage(std::wstring(tr(tool == NErase ? L"Brush size" : tool == NText ? L"Text size" : L"Thickness")) + L" " + std::to_wstring(v));
    return true;
}
void toggleNotesLayer() {
    gLayers.notes = !gLayers.notes;
    if (gLayers.notes) ++gLayerShows;
    else notesCancel();
    setMessage(tr(gLayers.notes ? L"Showed the notes" : L"Hid the notes"));
    shellMenusChanged();
    appState().dirty = true;
    notesPanelChanged();
}

// Alt+click: the color of the note there is the next one's.
void notesPickColor(float x, float y) {
    const int hit = notesSync() ? notesAt(x, y) : -1;
    if (hit < 0 || gNotes.notes.items[size_t(hit)].kind == MapNote::Kind::Image) return setMessage(tr(L"Alt+click a note to use its color"));
    gNotesStyle.color = int(gNotes.notes.items[size_t(hit)].color);
    shellSettingsChanged();
    notesPanelChanged();
    setMessage(tr(L"Selected the note color"));
}
// The mode, the tool or the tab changes: the text being typed goes on the map; a line or a shape under way goes.
void notesFinish() {
    shellNotesCommit();
    notesCancel();
}

// --- The paint ----------------------------------------------------------------------------------------------------------
draw::Color notesColor(uint32_t rgb) { return draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)); }

// A text's box on the map (its card too).
NoteBox notesTextBox(draw::Canvas& c, const MapNote& n) {
    const draw::Font old = c.setFont(c.font({draw::Face::Ui, n.size, false, false, false, true}));
    int w = 0;
    const std::vector<std::wstring> lines = notesLines(n.text);
    for (const std::wstring& t : lines) w = std::max(w, c.measure(t));
    const int h = int(lines.size()) * c.metrics().height, pad = n.background ? notesCardPad(n.size) : 0;
    c.setFont(old);
    return {n.x, n.y, n.x + w + 2 * pad, n.y + h + 2 * pad};
}
void notesPaintStroke(draw::Canvas& c, const MapNote& n, const std::vector<std::array<NotePoint, 4>>& pieces, float ox, float oy, float zoom) {
    using P = draw::Canvas::PointF;
    const draw::Color col = notesColor(n.color);
    if (!pieces.empty()) {
        std::vector<P> quads;
        quads.reserve(pieces.size() * 4);
        for (const auto& q : pieces)
            for (const NotePoint& p : q) quads.push_back({ox + p.x * zoom, oy + p.y * zoom});
        c.fillQuads(quads.data(), int(pieces.size()), col, uint8_t(std::clamp(n.fill, 0, 100) * 255 / 100));
    }
    std::vector<P> pts;
    pts.reserve(n.pts.size());
    for (size_t i = 0; i < n.pts.size(); ++i) {  // (points on the same pixel: the first; the last one always)
        const P p{ox + float(n.pts[i].first) * zoom, oy + float(n.pts[i].second) * zoom};
        if (pts.empty() || i + 1 == n.pts.size() || std::abs(p.x - pts.back().x) + std::abs(p.y - pts.back().y) >= 0.75f) pts.push_back(p);
    }
    c.smoothStroke(pts.data(), int(pts.size()), n.closed, col, std::max(1.0f, float(n.width) * zoom));
}
void notesPaintText(draw::Canvas& c, const MapNote& n, NoteBox box, float ox, float oy, float zoom) {
    const int l = int(std::lround(ox + float(box.left) * zoom)), t = int(std::lround(oy + float(box.top) * zoom)), r = int(std::lround(ox + float(box.right) * zoom)),
              b = int(std::lround(oy + float(box.bottom) * zoom));
    const int px = int(std::lround(float(n.size) * zoom));
    if (n.background) c.roundBox({l, t, r, b}, notesColor(n.color), draw::kNone, std::max(1.0f, float(n.size) * zoom / 6));
    const draw::Color ink = notesColor(notesInk(n));
    const std::vector<std::wstring> lines = notesLines(n.text);
    const int pad = n.background ? int(std::lround(float(notesCardPad(n.size)) * zoom)) : 0;
    const float lineH = float(b - t - 2 * pad) / float(lines.size());
    if (px < 5) {  // (too small to read: a bar for each line)
        const size_t most = std::max<size_t>(1, std::max_element(lines.begin(), lines.end(), [](const auto& x, const auto& y) { return x.size() < y.size(); })->size());
        for (size_t i = 0; i < lines.size(); ++i)
            if (const int top = t + pad + int(lineH * (float(i) + 0.3f)); !lines[i].empty())
                c.fill({l + pad, top, l + pad + std::max(1, int((r - l - 2 * pad) * lines[i].size() / most)), top + std::max(1, int(lineH * 0.4f))}, ink);
        return;
    }
    const draw::Font old = c.setFont(c.font({draw::Face::Ui, px, false, false, false, true}));
    // (the shadow of a dark text is light)
    const uint32_t rgb = notesInk(n);
    const bool dark = int(rgb >> 16 & 255) * 299 + int(rgb >> 8 & 255) * 587 + int(rgb & 255) * 114 < 60000;
    const draw::Color shade = dark ? draw::rgb(235, 235, 235) : draw::rgb(0, 0, 0);
    const int d = std::max(1, px / 14), room = r - l + px * 2;
    for (size_t i = 0; i < lines.size(); ++i) {
        const int x = l + pad, y = t + pad + int(std::lround(lineH * float(i)));
        const auto at = [&](int dx, int dy, draw::Color col) { c.text({x + dx, y + dy, x + dx + room, y + dy + int(lineH) + px}, lines[i], col, draw::kLeft); };
        if (!n.background && n.shadow) at(d, 0, shade), at(0, d, shade), at(d, d, shade);
        at(0, 0, ink);
    }
    c.setFont(old);
}

void notesPaintImage(draw::Canvas& c, const MapNote& n, draw::Rect r) {
    const int shows = std::clamp(100 - n.transparency, 0, 100);
    if (draw::Bitmap* b = notesPicture(n.picture, r.right - r.left)) {
        if (shows) c.bitmap(*b, {0, 0, b->width(), b->height()}, r, true, uint8_t(shows * 255 / 100));
        return;
    }
    // (its picture is not in the map: its place)
    c.frame(r, draw::rgb(180, 180, 180)), c.line(r.left, r.top, r.right, r.bottom, draw::rgb(180, 180, 180)), c.line(r.left, r.bottom, r.right, r.top, draw::rgb(180, 180, 180));
}

// The notes on the map view `view`, and in Notes mode the selection, what is under way and the brush at the mouse.
void notesPaint(draw::Canvas& c, draw::Rect view) {
    const AppState& app = appState();
    if (!gLayers.notes || !notesSync() || app.zoom <= 0) return;
    const float zoom = app.zoom, ox = float(view.left) - app.camX * zoom, oy = float(view.top) - app.camY * zoom;
    const std::vector<MapNote>& items = gNotes.notes.items;
    if (gNotes.shown.size() != items.size()) {
        gNotes.shown.assign(items.size(), {});
        for (size_t i = 0; i < items.size(); ++i) {
            const bool text = items[i].kind == MapNote::Kind::Text;
            gNotes.shown[i].box = text ? notesTextBox(c, items[i]) : noteBox(items[i]);
            if (!text && items[i].closed && items[i].fill > 0) gNotes.shown[i].pieces = fillPieces(items[i].pts);
        }
    }
    const bool on = notesToolOn() && !mapHeld();
    const auto [mx, my] = notesOffset();
    c.pushClip(gameViewClip(view));
    for (size_t i = 0; i < items.size(); ++i) {
        if (gNotes.editing && gNotes.editIndex == int(i)) continue;  // (the field shows it)
        const bool sel = on && notesSelected(int(i));
        if (!sel && notesHidden(int(i))) continue;
        const bool moves = sel && !items[i].locked, sizing = sel && gNotes.held == NotesHeld::Size;
        const NoteBox b = sizing ? noteBox(gNotes.sized) : gNotes.shown[i].box;
        const float x = ox + (moves ? float(mx) * zoom : 0), y = oy + (moves ? float(my) * zoom : 0);
        const draw::Rect r{int(x + float(b.left) * zoom), int(y + float(b.top) * zoom), int(x + float(b.right) * zoom) + 1, int(y + float(b.bottom) * zoom) + 1};
        if (r.right < view.left || r.left > view.right || r.bottom < view.top || r.top > view.bottom) continue;
        if (items[i].kind == MapNote::Kind::Text) notesPaintText(c, items[i], b, x, y, zoom);
        else if (items[i].kind == MapNote::Kind::Image) notesPaintImage(c, items[i], r);
        else notesPaintStroke(c, items[i], gNotes.shown[i].pieces, x, y, zoom);
        if (sel) {
            const int m = scale(3);
            const draw::Rect f{r.left - m, r.top - m, r.right + m, r.bottom + m};
            c.frame({f.left - 1, f.top - 1, f.right + 1, f.bottom + 1}, draw::rgb(0, 0, 0)), c.frame(f, kAccent);
            if (notesSizable() == int(i))
                for (const auto& [hx, hy] : {std::pair{f.left, f.top}, std::pair{f.right, f.top}, std::pair{f.right, f.bottom}, std::pair{f.left, f.bottom}}) {
                    const int d = scale(4);
                    c.fill({hx - d - 1, hy - d - 1, hx + d + 1, hy + d + 1}, draw::rgb(0, 0, 0)), c.fill({hx - d, hy - d, hx + d, hy + d}, kAccent);
                }
        }
    }
    if (on && !gNotes.editing) {
        MapNote n;
        if (notesPending(n))
            for (const MapNote& copy : notesCopies(n)) notesPaintStroke(c, copy, copy.closed && copy.fill > 0 ? fillPieces(copy.pts) : std::vector<std::array<NotePoint, 4>>{}, ox, oy, zoom);
        if (gNotes.held == NotesHeld::Box) {
            const auto px = [&](float v, float o) { return int(std::lround(o + v * zoom)); };
            const draw::Rect r{px(std::min(gNotes.fromX, gNotes.toX), ox), px(std::min(gNotes.fromY, gNotes.toY), oy), px(std::max(gNotes.fromX, gNotes.toX), ox) + 1,
                               px(std::max(gNotes.fromY, gNotes.toY), oy) + 1};
            c.fill(r, kAccent, 40), c.frame(r, kAccent);
        }
        const int tool = currentTool(app);
        if (app.mouseIn && (tool == NErase || (notesStrokeTool(tool) && gNotes.held == NotesHeld::None))) {  // the brush or the eraser
            float wx = 0, wy = 0;
            toWorld(app.mouseX, app.mouseY, wx, wy);
            const float d = std::max(3.0f, float(tool == NErase ? gNotesStyle.eraser : gNotesStyle.width) * zoom);
            for (const auto& [x, y] : app.ed->symmetricPoints(int(wx), int(wy))) {
                const float sx = ox + float(x) * zoom - d / 2, sy = oy + float(y) * zoom - d / 2;
                if (tool == NErase) c.smoothArc({sx, sy}, d, d, 0, 360, draw::rgb(0, 0, 0), 3.0f), c.smoothArc({sx, sy}, d, d, 0, 360, draw::rgb(255, 255, 255), 1.0f);
                else c.smoothEllipse({sx, sy}, d, d, notesColor(uint32_t(gNotesStyle.color))), c.smoothArc({sx, sy}, d, d, 0, 360, draw::rgb(0, 0, 0), 1.0f);
            }
        }
    }
    c.popClip();
}

// The cursor in Notes mode: the move cursor over a selected note, a text cursor for the Text tool.
draw::Cursor notesCursor(const AppState& app, int sx, int sy) {
    float x = 0, y = 0;
    toWorld(app, sx, sy, x, y);
    const int tool = currentTool(appState());
    if (gNotes.held == NotesHeld::Move) return draw::Cursor::SizeAll;
    const auto cornerCursor = [](int k) { return k % 2 ? draw::Cursor::SizeNESW : draw::Cursor::SizeNWSE; };
    if (gNotes.held == NotesHeld::Size) return cornerCursor(gNotes.corner);
    if (gNotes.held != NotesHeld::None) return draw::Cursor::Arrow;
    if (const int k = notesCornerAt(x, y); k >= 0) return cornerCursor(k);
    if (tool == NText) return draw::Cursor::IBeam;
    if (tool == NSelect && !gNotes.selected.empty())
        if (const int hit = notesAt(x, y); hit >= 0 && notesSelected(hit)) return draw::Cursor::SizeAll;
    return draw::Cursor::Arrow;
}
