// The Inspector on this system (core/views_inspector.inc): its pictures are the palette's, Edit unit type opens the type
// in Data (a project) or on the Map data page (a classic map), and Edit properties opens the properties of what is selected.
// Included by main_sdl.cpp after sdl_map_dialogs.inc.

InspectorView gInspectorSdl;

// The properties window of what is selected on the map (the Inspector, the selection bar). False: the selection has none.
bool showSelectionProperties() {
    if (!gState.ed || !gState.ed->isOpen()) return false;
    const Editor& ed = *gState.ed;
    if (gState.mode == Mode::Units && !ed.selection().empty()) showUnitProperties(ed.selection().front());
    else if (gState.mode == Mode::Sprites && !gState.selSprites.empty()) showSpriteProperties(gState.selSprites.front());
    else if (gState.mode == Mode::Locations && ed.locationUsed(ed.selectedLocation())) showLocationEdit(ed.selectedLocation());
    else return false;
    return true;
}

void sdlInspectorSetup() {
    if (gInspectorSdl.paintPicture) return;
    gInspectorSdl.paintPicture = [](draw::Canvas& c, draw::Rect box, Mode mode, int value, int owner) {
        if (draw::Bitmap* b = paletteBitmap(mode, value, owner)) drawPaletteArt(c, *b, box);
    };
    gInspectorSdl.openType = [](int type) {
        shellPost([type] {  // (after the button's own event: the workspace changes)
            if (activeProject() != nullptr || modTab()) setWorkspace(Workspace::Data), dataGoTo("units", type);
            else sdlMapDataShowUnit(type);
        });
    };
    gInspectorSdl.openProperties = [] {
        const bool map = gInspectorSdl.kind() == InspectorView::Kind::Map;
        shellPost([map] {  // (after the button's own event: a dialog's loop, or another workspace)
            if (map) command(ID_SCEN_PROPS);
            else showSelectionProperties();
        });
    };
}

// After each frame of the map: the selection or the map can be another one.
void sdlInspectorSync() {
    sdlInspectorSetup();
    if (gInspectorSdl.shown()) gInspectorSdl.sync();
}

void inspectorFlush() { gInspectorSdl.flush(); }
void inspectorSync() { sdlInspectorSync(); }
