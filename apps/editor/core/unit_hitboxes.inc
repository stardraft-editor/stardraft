// View > Overlays > Unit collision boxes: each unit's collision box (units.dat's unit size: left, up, right and down of
// its center), the box the game uses for where units can stand and for the pathing. Ground units, air units and
// buildings, of every player; a building's box can be smaller than its placement box (its tiles).

bool gUnitHitboxes = false;

void addUnitHitboxes(render::Scene& s) {
    const AppState& app = appState();
    if (!gUnitHitboxes || !app.ed || !app.ed->isOpen()) return;
    const Editor& ed = *app.ed;
    const uint32_t col = overlayRgba(kOcHitbox, 0xE0);
    for (const Unit& u : ed.units()) {
        if (u.type >= ed.unitTypes().size()) continue;
        const UnitType& t = ed.unitTypes()[u.type];
        outline(s, Rect{u.x - t.sizeLeft, u.y - t.sizeUp, u.x + t.sizeRight + 1, u.y + t.sizeDown + 1}, col, 1.0f);  // (thin: #dev-contributors found 1.5 too thick)
    }
}

void unitHitboxesToggle() {
    gUnitHitboxes = !gUnitHitboxes;
    shellMenusChanged();
    appState().dirty = true;
    setMessage(tr(gUnitHitboxes ? L"Unit collision boxes: the box of each unit that the game uses for its place and its way"
                                : L"Unit collision boxes are hidden"));
}
