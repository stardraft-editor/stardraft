// The Inspector on this system (core/views_inspector.inc): its pictures are the palette's, and Edit unit type opens the type
// in Data (a project) or on the Map data page (a classic map). Included by main_sdl.cpp after sdl_map_dialogs.inc.

InspectorView gInspectorSdl;

void sdlInspectorSetup() {
    if (gInspectorSdl.paintPicture) return;
    gInspectorSdl.paintPicture = [](draw::Canvas& c, draw::Rect box, Mode mode, int value, int owner) {
        if (draw::Bitmap* b = paletteBitmap(mode, value, owner)) drawPaletteArt(c, *b, box);
    };
    gInspectorSdl.openType = [](int type) {
        shellPost([type] {  // (after the button's own event: the workspace changes)
            if (activeProject() != nullptr) setWorkspace(Workspace::Data), dataGoTo("units", type);
            else sdlMapDataShowUnit(type);
        });
    };
}

// After each frame of the map: the selection or the map can be another one.
void sdlInspectorSync() {
    sdlInspectorSetup();
    if (gInspectorSdl.shown()) gInspectorSdl.sync();
}

void inspectorFlush() { gInspectorSdl.flush(); }
