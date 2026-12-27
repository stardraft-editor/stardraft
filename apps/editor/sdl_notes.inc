// Notes: the field in which a text is typed at its place on the map (core/notes_tool.inc: gNotes.draft). Enter makes a new
// line; Esc, Ctrl+Enter, a click on the map or another view puts the text on the map.

struct NotesField {
    kit::TextField field;
    bool added = false;
};
NotesField& notesField() {
    static NotesField& f = *new NotesField;  // (a child of the map view while the program runs)
    return f;
}

void shellNotesCommit() {
    if (!gNotes.editing) return;
    const std::wstring typed = notesField().field.text();  // (a copy: the field empties)
    notesEditDone(typed);
    invalidateMapView();
}

void shellNotesEdit(bool on) {
    if (!gRoot) return;
    NotesField& n = notesField();
    if (!n.added) {
        if (!on) return;
        n.added = true;
        n.field.setMultiline(true), n.field.setWrap(false);
        n.field.setMaxLength(MapNotes::kMaxLetters / 4);  // (a letter: at most 4 bytes in the file)
        n.field.onEnter = n.field.onEscape = [] { gRoot->map.focus(); };  // (onFocusLost does the rest)
        n.field.onFocusLost = [] { shellNotesCommit(); };
        n.field.onChange = [] { invalidateMapView(); };
        gRoot->map.add(n.field, draw::Rect(0, 0, 0, 0));
    }
    n.field.setVisible(on);
    n.field.setText(on ? widen(gNotes.draft.text) : std::wstring());
    invalidateMapView();
    if (on) n.field.focus();
}

// Each paint of the map: the field is where the text will be, as large as it is.
void notesFieldPlace(draw::Canvas& c) {
    if (!gNotes.editing || !notesField().added) return;
    kit::TextField& f = notesField().field;
    const MapNote& n = gNotes.draft;
    const int px = std::clamp(int(std::lround(float(n.size) * gState.zoom)), scale(13), scale(72));
    if (f.fontDesc().px != px) f.setFont({draw::Face::Ui, px, false, false, false, true});
    const draw::Font old = c.setFont(c.font({draw::Face::Ui, px, false, false, false, true}));
    const std::wstring typed = f.text() + f.composition();
    int w = px * 4, lines = 1;
    for (size_t at = 0; at <= typed.size();) {
        const size_t end = std::min(typed.find(L'\n', at), typed.size());
        w = std::max(w, c.measure(typed.substr(at, end - at)));
        if (at = end + 1; at <= typed.size()) ++lines;
    }
    const int h = lines * c.metrics().height;
    c.setFont(old);
    const int W = std::min(gRoot->map.width(), w + scale(28)), H = std::min(gRoot->map.height(), h + scale(10));
    const int pad = n.background ? notesCardPad(n.size) : 0;
    const int x = int(std::lround((float(n.x + pad) - gState.camX) * gState.zoom)) - scale(6), y = int(std::lround((float(n.y + pad) - gState.camY) * gState.zoom)) - scale(3);
    const draw::Rect r{std::clamp(x, 0, gRoot->map.width() - W), std::clamp(y, 0, gRoot->map.height() - H), 0, 0};
    f.setFrame({r.left, r.top, r.left + W, r.top + H});
}
