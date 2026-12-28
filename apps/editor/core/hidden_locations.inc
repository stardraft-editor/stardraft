// Hidden locations (OBJ-114): a location that the map does not draw and a click does not find, so that the ones in it can be
// worked on. The eye in the lists of the locations and Hide in a location's menu do it. The map's data keeps which
// ("HiddenLocations", and "ShownLocations": the ones far outside the map that the user shows; no undo step, no change of the
// map). View > Map content >
// Hidden locations shows them all again for a while; a selected one always shows (the Locations list selects it).

struct HiddenLocations {
    const Editor* ed = nullptr;
    std::set<int> hidden, shown;
};
HiddenLocations gHiddenLocs;
bool gShowHiddenLocations = false;

void forgetHiddenLocations() { gHiddenLocs = {}; }  // (a new map can get the address of a closed one)
void keepHiddenLocations(Editor& ed) {
    for (const auto& [name, set] : {std::pair{"HiddenLocations", &gHiddenLocs.hidden}, std::pair{"ShownLocations", &gHiddenLocs.shown}}) {
        std::vector<std::string> list;
        for (int i : *set) list.push_back(std::to_string(i));
        ed.setMapValue(name, list.empty() ? std::nullopt : std::optional<stardraft::Settings::Value>(list), false);
    }
}
std::set<int>& hiddenLocations(const Editor& ed) {
    if (gHiddenLocs.ed != &ed) {
        gHiddenLocs.ed = &ed, gHiddenLocs.hidden.clear(), gHiddenLocs.shown.clear();
        for (const auto& [name, set] : {std::pair{"HiddenLocations", &gHiddenLocs.hidden}, std::pair{"ShownLocations", &gHiddenLocs.shown}})
            if (const auto v = ed.mapValue(name))
                if (const auto* l = std::get_if<std::vector<std::string>>(&*v))
                    for (const std::string& s : *l) set->insert(std::atoi(s.c_str()));
    }
    // (a deleted one: its place can be another's, so it goes from the map's data too)
    const auto gone = [&](int i) { return i < 0 || i >= ed.locationCount() || !ed.locationUsed(i); };
    if (!ed.looking() && std::erase_if(gHiddenLocs.hidden, gone) + std::erase_if(gHiddenLocs.shown, gone))
        if (Editor* open = appState().ed.get(); open == &ed) keepHiddenLocations(*open);
    return gHiddenLocs.hidden;
}
// An edge more than a map's length outside the map (w x h px): no place that an author gave it. A map protection writes random
// numbers in the locations (the map's triggers put them right in the game): some 250 boxes, many over the whole map, whose
// see-through fills together hide it (OBJ-126).
constexpr bool locationFarOutside(const Rect& r, int w, int h) {
    const auto outside = [](int v, int size) { return v < -size || v > 2 * size; };
    return outside(r.left, w) || outside(r.right, w) || outside(r.top, h) || outside(r.bottom, h);
}
static_assert(!locationFarOutside({0, 0, 4096, 4096}, 4096, 4096) && !locationFarOutside({-32, 64, 4200, 128}, 4096, 4096));  // (also a little outside)
static_assert(locationFarOutside({-2136240987, -1895216514, 684512721, -902629347}, 4096, 4096) && locationFarOutside({64, 64, 128, 351572577}, 8192, 8192));
bool locationFarOutside(const Editor& ed, int i) { return locationFarOutside(ed.locationRect(i), ed.width() * 32, ed.height() * 32); }
// Its eye is off: the user hid it, or it is far outside the map and the user did not show it.
bool locationIsHidden(const Editor& ed, int i) {
    return hiddenLocations(ed).count(i) != 0 || (gHiddenLocs.shown.count(i) == 0 && locationFarOutside(ed, i));
}
// The map shows it, and a click finds it.
bool locationShows(const Editor& ed, int i) {
    return gShowHiddenLocations || ed.locationSelected(i) || !locationIsHidden(ed, i);
}
// The locations at a map point that show, the smallest first, and the first of them (-1: none).
std::vector<int> shownLocationsAt(const Editor& ed, int x, int y) {
    std::vector<int> out = ed.locationsAt(x, y);
    std::erase_if(out, [&](int i) { return !locationShows(ed, i); });
    return out;
}
int shownLocationAt(const Editor& ed, int x, int y) {
    for (int i : shownLocationsAt(ed, x, y))
        if (i != kAnywhereLocation) return i;
    return -1;
}
void rebuildList(AppState& app);
// Hides or shows the selected locations with `loc` (it alone when it is not one of them).
void setLocationsHidden(Editor& ed, int loc, bool hide) {
    std::vector<int> which = ed.selectedLocations();
    if (std::find(which.begin(), which.end(), loc) == which.end()) which = {loc};
    std::set<int>& hidden = hiddenLocations(ed);
    for (int i : which) {
        if (i == kAnywhereLocation) continue;
        if (hide) hidden.insert(i), gHiddenLocs.shown.erase(i);
        else if (hidden.erase(i); locationFarOutside(ed, i)) gHiddenLocs.shown.insert(i);
        if (hide && ed.locationSelected(i)) ed.removeLocationSelection(i);  // (a selected one shows)
    }
    keepHiddenLocations(ed);
    rebuildList(appState());
    shellOtherLocationRows();
    appState().dirty = true;
}
// The eye at the right of a location's row: under the mouse, and always while the location is hidden. Anywhere has none: it
// does not hide.
draw::Rect locationEyeRect(const draw::Rect& row) {
    const int mid = (row.top + row.bottom) / 2;
    return {row.right - scale(26), mid - scale(11), row.right - scale(4), mid + scale(11)};
}
// `hot`: the mouse is on the row; `over`: on the eye. The row's name ends at the returned x.
int drawLocationEye(draw::Canvas& c, const draw::Rect& row, int loc, bool hot, bool over) {
    const Editor* ed = appState().ed.get();
    if (!ed || loc < 0 || loc == kAnywhereLocation || !ed->locationUsed(loc)) return row.right - scale(8);
    const bool hidden = locationIsHidden(*ed, loc);
    if (!hidden && !hot) return row.right - scale(8);
    const draw::Rect eye = locationEyeRect(row);
    kitpaint::drawIconFace(c, eye, hidden ? UiIcon::ShowOff : UiIcon::Show, kitpaint::Tone::Quiet, false, over);
    return eye.left - scale(4);
}
// Locations got other numbers (`to`: from 1): the hidden ones and the shown ones stay the same locations.
void moveHiddenLocations(Editor& ed, const std::map<int, int>& to) {
    hiddenLocations(ed);
    for (std::set<int>* set : {&gHiddenLocs.hidden, &gHiddenLocs.shown}) {
        std::set<int> now;
        for (const int i : *set) {
            const auto it = to.find(i + 1);
            now.insert(it == to.end() ? i : it->second - 1);
        }
        *set = std::move(now);
    }
    keepHiddenLocations(ed);
}
// A click on the eye: the location, or all the selected ones when it is one of them.
void locationEyeClick(int loc) {
    Editor* ed = appState().ed.get();
    if (!ed || loc == kAnywhereLocation || !ed->locationUsed(loc)) return;
    if (ed->looking()) return setMessage(tr(L"Restore this snapshot to edit it"));  // (as the location's menu)
    setLocationsHidden(*ed, loc, !locationIsHidden(*ed, loc));
}
