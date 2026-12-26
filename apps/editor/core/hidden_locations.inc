// Hidden locations (OBJ-114): a location that the map does not draw and a click does not find, so that the ones in it can be
// worked on. The map's data keeps which ("HiddenLocations": no undo step, no change of the map). View > Map content >
// Hidden locations shows them all again for a while; a selected one always shows (the Locations list selects it).

struct HiddenLocations {
    const Editor* ed = nullptr;
    std::set<int> hidden;
};
HiddenLocations gHiddenLocs;
bool gShowHiddenLocations = false;

void forgetHiddenLocations() { gHiddenLocs = {}; }  // (a new map can get the address of a closed one)
void keepHiddenLocations(Editor& ed) {
    std::vector<std::string> list;
    for (int i : gHiddenLocs.hidden) list.push_back(std::to_string(i));
    ed.setMapValue("HiddenLocations", list.empty() ? std::nullopt : std::optional<stardraft::Settings::Value>(list), false);
}
std::set<int>& hiddenLocations(const Editor& ed) {
    if (gHiddenLocs.ed != &ed) {
        gHiddenLocs.ed = &ed, gHiddenLocs.hidden.clear();
        if (const auto v = ed.mapValue("HiddenLocations"))
            if (const auto* l = std::get_if<std::vector<std::string>>(&*v))
                for (const std::string& s : *l) gHiddenLocs.hidden.insert(std::atoi(s.c_str()));
    }
    // (a deleted one: its place can be another's, so it goes from the map's data too)
    if (!ed.looking() && std::erase_if(gHiddenLocs.hidden, [&](int i) { return i < 0 || i >= ed.locationCount() || !ed.locationUsed(i); }))
        if (Editor* open = appState().ed.get(); open == &ed) keepHiddenLocations(*open);
    return gHiddenLocs.hidden;
}
bool locationIsHidden(const Editor& ed, int i) { return hiddenLocations(ed).count(i) != 0; }
// An edge more than a map's length outside the map (w x h px): no place that an author gave it. A map protection writes random
// numbers in the locations (the map's triggers put them right in the game): some 250 boxes, many over the whole map, whose
// see-through fills together hide it (OBJ-126).
constexpr bool locationFarOutside(const Rect& r, int w, int h) {
    const auto far = [](int v, int size) { return v < -size || v > 2 * size; };
    return far(r.left, w) || far(r.right, w) || far(r.top, h) || far(r.bottom, h);
}
static_assert(!locationFarOutside({0, 0, 4096, 4096}, 4096, 4096) && !locationFarOutside({-32, 64, 4200, 128}, 4096, 4096));  // (also a little outside)
static_assert(locationFarOutside({-2136240987, -1895216514, 684512721, -902629347}, 4096, 4096) && locationFarOutside({64, 64, 128, 351572577}, 8192, 8192));
// The map shows it, and a click finds it.
bool locationShows(const Editor& ed, int i) {
    if (gShowHiddenLocations || ed.locationSelected(i)) return true;
    return !locationIsHidden(ed, i) && !locationFarOutside(ed.locationRect(i), ed.width() * 32, ed.height() * 32);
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
        if (hide) hidden.insert(i);
        else hidden.erase(i);
    }
    if (hide) ed.selectLocation(-1);  // (a selected one shows)
    keepHiddenLocations(ed);
    rebuildList(appState());
    appState().dirty = true;
}
