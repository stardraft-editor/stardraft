// The mark next to the mouse on the map (MapView::paintOver paints it): while a modifier key is down and a click or a
// drag there would do something else because of it, the icon of what the key does: Add puts in the selection, Remove
// takes out of it, Pipette picks. It follows mapMouseDown and mapMouseUp (core/map_input.inc); a new modifier there gets its mark here too.
// With no effect at that place (no selection to take out of, nothing under the pipette, a tool with no such key): no mark.

constexpr UiIcon kNoModMark = UiIcon::Count;

// Alt+click would take something (pipette): the same tests, with no change to the pick.
bool pipetteFinds(AppState& app, float wx, float wy) {
    Editor& ed = *app.ed;
    switch (app.mode) {
    case Mode::Terrain:
        if (app.terrainRect && !gTiles->solid) {
            const int tx = int(wx) / 32, ty = int(wy) / 32;
            return !gTiles->stamps && wx >= 0 && wy >= 0 && tx < ed.width() && ty < ed.height();
        }
        return ed.terrainAt(int(wx), int(wy)) != 0;
    case Mode::Units: return ed.unitAt(int(wx), int(wy)) >= 0;
    case Mode::Doodads: return ed.doodadAt(int(wx), int(wy)) >= 0;
    case Mode::Sprites: {
        return mapSpriteAt(ed, int(wx), int(wy)) >= 0;  // (a sprite or a unit's sprite)
    }
    case Mode::Locations: return shownLocationAt(ed, int(wx), int(wy)) >= 0;
    default: return false;
    }
}

// What Shift does to a shape tool (terrain_shapes.inc), or kNoModMark.
UiIcon shapeShiftMark(int tool) {
    switch (tool) {
    case TLine:
    case TPolygon: return UiIcon::Lock;
    case TRect:
    case TRectFill: return UiIcon::ShapeSquare;
    case TEllipse:
    case TEllipseFill: return UiIcon::ShapeCircle;
    case TDiamond:
    case TDiamondFill: return UiIcon::Diamond;
    case TRamp: return UiIcon::Erase;
    default: return kNoModMark;
    }
}

// A press in a selection of objects (selectItemAt, Units): on one, the key takes it in or out; on the ground, a box adds.
UiIcon itemSelectMark(bool hit, bool selected) { return hit && selected ? UiIcon::Remove : UiIcon::Add; }

// Rectangle's Select: a Ctrl click at the map point on a tile out of the selection adds that tile to the ones to place (mapMouseUp; a drag
// from it takes the tiles out of the selection).
bool ctrlClickPicksTile(const AppState& app, float wx, float wy) {
    return app.terrainRect && !gTiles->stamps && !gTiles->solid && !terrainSelHas(int(std::floor(wx / 32)), int(std::floor(wy / 32)));
}

// The drag under way: the keys that it reads while it goes on, and what its press chose (that stays after the key is up).
// The mode's objects have a selection (units, doodads, sprites, locations): only then Add and Remove marks show.
bool modeHasSelection(const AppState& app) {
    switch (app.mode) {
    case Mode::Units: return !app.ed->selection().empty();
    case Mode::Doodads: return !app.selDoodads.empty();
    case Mode::Sprites: return !app.selSprites.empty();
    case Mode::Locations: return !app.ed->selectedLocations().empty();
    default: return false;
    }
}

// What Shift and Ctrl do to what is placed (core/app_state.inc: placeUnitsAnywhere and the others): Unlock places it
// anywhere, Grid is the opposite of its snap, Terrain or Doodads what a doodad becomes. With both keys, Shift's. The same
// for what a drag moves on the map (movesOnMap).
UiIcon placeModMark(const AppState& app, bool shift, bool ctrl) {
    const bool erase = objectEraseOn() && !app.pasting && !app.pastingItems;
    const bool moves = movesOnMap(app);
    if (erase || !(app.palette >= 0 || app.pasting || app.pastingItems || moves)) return kNoModMark;
    const int tool = currentTool(app);
    switch (app.mode) {
    case Mode::Units:
        if (tool == UReplace && !app.pasting) return kNoModMark;
        if (shift && (!app.allowIllegalUnits || placesNearZone(app))) return UiIcon::Unlock;
        return ctrl && (tool == UPlace || app.pasting) ? UiIcon::Grid : kNoModMark;
    case Mode::Doodads:
        if (shift && app.doodadCheck) return UiIcon::Unlock;
        if (!ctrl || (moves && !moveDoodadsToTerrain(app))) return kNoModMark;
        return app.doodadsToTerrain ? UiIcon::Doodads : UiIcon::Terrain;
    case Mode::Sprites: return ctrl ? UiIcon::Grid : kNoModMark;
    case Mode::Locations: return ctrl && (app.pastingItems || moves) ? UiIcon::Grid : kNoModMark;
    default: return kNoModMark;
    }
}

UiIcon dragModMark(AppState& app, float wx, float wy, bool shift, bool ctrl) {
    switch (app.drag) {
    case Drag::TerrainSelect:
        if (app.terrainSelOp == 2 && !app.dragMoved && ctrlClickPicksTile(app, app.dragWX, app.dragWY)) return UiIcon::Add;
        if (!app.hasTerrainSel) return kNoModMark;  // (nothing to add to or take from)
        return app.terrainSelOp == 1 ? UiIcon::Add : app.terrainSelOp == 2 ? UiIcon::Remove : kNoModMark;
    case Drag::BoxSelect: return (shift || ctrl) && modeHasSelection(app) ? UiIcon::Add : kNoModMark;
    case Drag::MoveUnits:
    case Drag::MoveDoodad:
    case Drag::MoveSprite:
    case Drag::LocMove: return movesOnMap(app) ? placeModMark(app, shift, ctrl) : kNoModMark;
    case Drag::PlaceStroke:
    case Drag::PasteUnitsStroke:
    case Drag::Spray: return app.mode == Mode::Terrain ? kNoModMark : placeModMark(app, shift, ctrl);
    case Drag::Tiles: return gTiles->scatter && !gTilesPasteDrag && tilesStampOn() ? UiIcon::Jumble : kNoModMark;
    case Drag::Shape:
        if (gShape.tool == TRamp) return gShape.unramp ? shapeShiftMark(TRamp) : kNoModMark;
        return shift ? shapeShiftMark(gShape.tool) : kNoModMark;
    case Drag::LocCreate: {
        const Rect r = previewLocationRect(wx, wy);
        if (r.right - r.left >= 8 && r.bottom - r.top >= 8) return shift ? UiIcon::MirrorTopBottom : ctrl ? UiIcon::Grid : kNoModMark;
        if (app.locToggle < 0 || !app.ed->locationUsed(app.locToggle) || !modeHasSelection(app)) return kNoModMark;
        return itemSelectMark(true, app.ed->locationSelected(app.locToggle));
    }
    default: return kNoModMark;
    }
}

UiIcon terrainModMark(AppState& app, float wx, float wy, bool shift, bool ctrl) {
    const Editor& ed = *app.ed;
    const int tool = currentTool(app);
    if (tool == TMoveSel || tool == TErase || isFogTool(tool)) return kNoModMark;
    if (isMeasureTool(tool)) return ctrl ? UiIcon::Remove : kNoModMark;  // (Ctrl: the tiles come out of the marks)
    if (isShapeTool(tool) && !(ctrl && !gTiles->stamps)) {
        if (!shift) return kNoModMark;
        if (tool == TBridge || tool == TRamp || !app.terrainRect) {
            if (!ed.canPaintTerrain() || (tool != TBridge && tool != TRamp && app.palette <= 0)) return kNoModMark;
        } else if (!tilesHavePick()) {
            return kNoModMark;
        }
        return shapeShiftMark(tool);
    }
    if (tool == TWand || tool == TEdges || tool == TLasso) return !app.hasTerrainSel ? kNoModMark : ctrl ? UiIcon::Remove : shift ? UiIcon::Add : kNoModMark;
    if (app.terrainRect && !(gTiles->solid && ctrl && tool != TSelect)) {  // (tilesMouseDown)
        if (tool == TSelect) {
            if (app.terrainPasting && ed.hasTileClipboard()) return kNoModMark;
            if (shift) return app.hasTerrainSel ? UiIcon::Add : kNoModMark;
            if (!ctrl) return kNoModMark;
            if (ctrlClickPicksTile(app, wx, wy)) return UiIcon::Add;
            return app.hasTerrainSel ? UiIcon::Remove : kNoModMark;
        }
        if (ctrl && !gTiles->stamps) return UiIcon::Add;  // (the tile joins the selected ones; Custom: Ctrl does nothing, Shift still does)
        if (!shift || !tilesHavePick()) return kNoModMark;
        if (tool == TFill) return UiIcon::SelectAll;
        return tool == TBrush && tilesStampOn() ? UiIcon::Jumble : kNoModMark;
    }
    if (!ed.canPaintTerrain()) return kNoModMark;
    if (tool == TSelect && !app.terrainPasting) {
        if (shift) return app.hasTerrainSel ? UiIcon::Add : kNoModMark;
        if (ctrl && app.hasTerrainSel) return UiIcon::Remove;
    }
    if (ctrl) return UiIcon::Pipette;
    return tool == TFill && app.palette > 0 && ed.terrainAt(int(wx), int(wy)) != uint16_t(app.palette) ? UiIcon::SelectAll : kNoModMark;
}

bool mapBrushActive(const AppState& app);  // (core/map_input.inc)

// What Alt + wheel does at (wx, wy) (mapWheel, also with Ctrl or Shift): the palette's next doodad or the brush size (a
// value up or down), or the tile's next variation (Terrain with no brush and no Ctrl, a tile with no doodad on it, the
// layer shown, no paste). kNoModMark: nothing.
UiIcon altWheelMark(AppState& app, float wx, float wy, bool ctrl) {
    if ((app.mode == Mode::Doodads && !objectSprayOn() && app.palette >= 0) || mapBrushActive(app)) return UiIcon::Sort;
    if (app.mode != Mode::Terrain || ctrl || modeLayerHidden() || app.pasting || wx < 0 || wy < 0) return kNoModMark;
    const int tx = int(wx) / 32, ty = int(wy) / 32;
    if (app.ed->doodadAt(tx * 32 + 16, ty * 32 + 16) >= 0) return kNoModMark;  // (setTileVariation does not change it)
    if (ModVariations mv; modVariations(*app.ed, tx, ty, mv)) return mv.values.size() > 1 ? UiIcon::Shuffle : kNoModMark;  // (a mod terrain's rect)
    return tileVariations(*app.ed, mapTileAt(*app.ed, tx, ty)).subs.size() > 1 ? UiIcon::Shuffle : kNoModMark;
}

// The mark at the point (sx, sy) of the map view with the keys `mods` down (draw::Mods). kNoModMark: none.
UiIcon mapModMark(AppState& app, int sx, int sy, unsigned mods) {
    bool mapResizeOn();  // (Edit > Resize map: no mark of a mode's tool)
    if (mapResizeOn() || mapPickActive()) return kNoModMark;  // (a trigger value's pick: no tool works)
    if (!app.ed || !app.ed->isOpen()) return kNoModMark;
    Editor& ed = *app.ed;
    const bool shift = mods & draw::kShift, ctrl = mods & draw::kCtrl, alt = mods & draw::kAlt;
    float wx, wy;
    toWorld(app, sx, sy, wx, wy);
    if (app.drag != Drag::None) return dragModMark(app, wx, wy, shift, ctrl);
    if (!shift && !ctrl && !alt) return kNoModMark;
    // (off the map: the tools of Terrain have no tile, only Alt + wheel's brush size; a box of objects can start there)
    if (app.mode == Mode::Terrain && (wx < 0 || wy < 0 || wx >= ed.width() * 32.0f || wy >= ed.height() * 32.0f))
        return alt && mapBrushActive(app) ? UiIcon::Sort : kNoModMark;
    if (alt) {
        // (Terrain, and Ctrl + Alt or Shift + Alt: the wheel's mark first, as their click is Ctrl's (Terrain: Alt + click
        // does what Ctrl + click does); Alt alone in the other modes: the click's mark first, then the wheel's)
        if (app.mode == Mode::Terrain || shift || ctrl)
            if (const UiIcon w = altWheelMark(app, wx, wy, ctrl); w != kNoModMark) return w;
        if (app.mode == Mode::Units && app.palette < 0 && !app.pasting && !modeLayerHidden() && ed.unitsAt(int(wx), int(wy)).size() > 1) return UiIcon::Log;
        if (pipetteFinds(app, wx, wy)) return app.mode == Mode::Locations ? UiIcon::Copy : UiIcon::Pipette;
        if (const UiIcon w = altWheelMark(app, wx, wy, ctrl); w != kNoModMark) return w;  // (the click does nothing: the wheel's)
    }
    if (modeLayerHidden() || mapLayersEraseOn(app) || app.mode == Mode::Layers) return kNoModMark;
    if (const UiIcon place = placeModMark(app, shift, ctrl); place != kNoModMark) return place;
    if (app.pasting) return kNoModMark;
    if (objectEraseOn() && !app.pastingItems) return kNoModMark;
    const int tool = currentTool(app);
    switch (app.mode) {
    case Mode::Units: {
        if ((!shift && !ctrl) || tool == UFill || tool == USpray || tool == UReplace || app.palette >= 0 || ed.selection().empty()) return kNoModMark;
        const int hit = ed.unitAt(int(wx), int(wy));
        if (hit >= 0 && shift && !ctrl && ed.isSelected(hit)) return kNoModMark;  // (Shift keeps a selected unit; only Ctrl takes it out)
        return itemSelectMark(hit >= 0, hit >= 0 && ed.isSelected(hit));
    }
    case Mode::Terrain: return shift || ctrl ? terrainModMark(app, wx, wy, shift, ctrl) : kNoModMark;
    case Mode::Doodads: {
        if ((!shift && !ctrl) || tool == DFill || tool == DSpray || app.palette >= 0 || app.pastingItems || app.selDoodads.empty()) return kNoModMark;
        const int hit = ed.doodadAt(int(wx), int(wy));
        return itemSelectMark(hit >= 0, std::find(app.selDoodads.begin(), app.selDoodads.end(), hit) != app.selDoodads.end());
    }
    case Mode::Sprites: {
        if ((!shift && !ctrl) || app.palette >= 0 || app.pastingItems || app.selSprites.empty()) return kNoModMark;
        const int hit = mapSpriteAt(ed, int(wx), int(wy));
        return itemSelectMark(hit >= 0, std::find(app.selSprites.begin(), app.selSprites.end(), hit) != app.selSprites.end());
    }
    case Mode::Locations: {
        if (app.pastingItems) return kNoModMark;
        const bool adds = shift || ctrl;
        const int edges = locationEdgesAt(wx, wy), inside = shownLocationAt(ed, int(wx), int(wy));
        if (alt && !edges) return adds ? UiIcon::Add : UiIcon::Select;
        if (!adds) return kNoModMark;
        if (inside < 0) return shift ? UiIcon::MirrorTopBottom : UiIcon::Grid;  // (Shift + drag: an inverted location; Ctrl: its snap)
        return ed.selectedLocations().empty() ? kNoModMark : itemSelectMark(true, ed.locationSelected(inside));
    }
    default: return kNoModMark;
    }
}
