// The timeline's parts of this program (View > Panels > Timeline; the strip and the playback are core/views_timeline.inc): what it
// asks of the window, its menus, Restore, and the check of the tests.

void timelineRepaint() {
    if (gRoot) gRoot->map.invalidate(), gRoot->minimap.invalidate(), gTimelineView.invalidate();
}
void timelineKeysToMap() {
    if (gRoot && !gTimelineView.hasFocus()) gRoot->map.focus();  // (a search box took Space as its text)
}

// A right click on state n (the strip, or the map while it shows an earlier state).
void timelineMenu(draw::View& from, draw::Point at, int n) {
    const MapHistory* h = timelineHistory();
    if (!h || !gRoot) return;
    timelinePause();
    std::vector<kit::MenuItem> items = sdlSnapshotItems(n, *gRoot);
    const auto item = [&](const wchar_t* label, bool enabled, std::function<void()> run) {
        kit::MenuItem it;
        it.label = tr(label), it.enabled = enabled, it.run = std::move(run);
        items.push_back(std::move(it));
    };
    kit::MenuItem line;
    line.separator = true;
    items.push_back(line);
    item(L"Restore", n < int(h->size()) && !collabMapShared(), [n] { timelineRestore(n); });
    item(L"Export snapshot\x2026", true, [n] { sdlExportSnapshot(n); });
    items.push_back(line);
    item(L"Map history\x2026", true, [n] { sdlShowMapHistory(n); });
    sdlPopupMenu(from, at, std::move(items), sdlFeedbackOn(from, at, L"Timeline"));
}
void timelineSpeedMenu(draw::View& from, draw::Point at) {
    const MapHistory* h = timelineHistory();
    if (!h) return;
    std::vector<kit::MenuItem> items;
    for (const float s : kTimelineSpeeds) {
        kit::MenuItem it;
        it.label = timelineSpeedText(s), it.radio = true, it.checked = s == timelineSpeed(*h);
        it.run = [s] { gTimeline.speed = s, timelineRepaint(); };
        items.push_back(std::move(it));
    }
    sdlPopupMenu(from, at, std::move(items), sdlFeedbackOn(from, at, L"Timeline"));
}
void sdlExportTimelineVideo();  // (sdl_timeline_video.inc)
void timelineMoreMenu(draw::View& from, draw::Point at) {
    std::vector<kit::MenuItem> items(2);
    items[0].label = tr(L"Follow edits"), items[0].checked = gDock.timelineFollow;
    items[0].run = [] { gDock.timelineFollow = !gDock.timelineFollow, saveDock(), timelineFollowStart(); };
    items[1].label = tr(L"Natural isometric edges"), items[1].checked = gDock.timelineEdges, items[1].enabled = timelineImmersive();  // (only it lays a stroke in steps)
    items[1].run = [] { gDock.timelineEdges = !gDock.timelineEdges, saveDock(); };
    if (immersiveMode()) {
        kit::MenuItem own;
        own.label = tr(L"Immersive mode"), own.checked = timelineImmersive();
        own.run = [] {
            const bool on = !timelineImmersive();
            timelinePause();
            gDock.timelineImmersive = on ? 1 : 2, saveDock(), timelineRepaint();
        };
        items.insert(items.begin() + 1, std::move(own));
    }
    if (stardraft::VideoWriter::available()) {
        kit::MenuItem line, video;
        line.separator = true;
        video.label = tr(L"Export video\x2026"), video.enabled = timelineHistory() && timelineHistory()->size(), video.run = [] { sdlExportTimelineVideo(); };
        items.push_back(line), items.push_back(std::move(video));
    }
    kit::MenuItem line, list, keep;
    line.separator = true;
    list.label = tr(L"Map history\x2026"), list.run = [] { sdlShowMapHistory(gTimeline.at); };
    keep.label = tr(L"Keep history"), keep.checked = true, keep.run = [] { timelineHistoryOff(); };
    items.push_back(line), items.push_back(std::move(list)), items.push_back(std::move(keep));
    sdlPopupMenu(from, at, std::move(items), sdlFeedbackOn(from, at, L"Timeline"));
}
void timelineRestore(int n) {
    timelinePause();
    if (const MapHistory* h = timelineHistory(); h && n < int(h->size())) sdlRestoreSnapshot(n);  // (the newest one is the map)
}

// --check timelineway (after the inputs): 400 more entries, and Play with none of them read yet, as in the window (a snapshot
// else shows each state at once): what shows in each frame of the first way back, the time that went by, and the strip's state.
void sdlTimelineWayCheck() {
    if (!timelineHistory()) return void(std::printf("timeline way: no history\n"));
    Editor& ed = *gState.ed;
    for (int k = 0; k < 400; ++k) ed.placeUnit(0, 0, 64 + 8 * (k % 100), 64 + 8 * (k / 100)), ed.history();
    timelineFrame();
    gTimeline.walk.clear(), gTimelineByWait = false;
    std::string way;
    timelinePlay();
    for (int k = 0; k < 20; ++k) {
        way += " " + std::to_string(gTimeline.at);
        if (gTimeline.want < 0) break;
        if (gTimeline.spent > 0 || timelineAt(*timelineHistory()) != 0) way += "(WRONG)";
        timelineFrame();
    }
    std::printf("timeline way:%s, %s\n", way.c_str(), gTimeline.playing ? "playing" : "paused");
    gTimelineByWait = true, timelineNow();
}

// --check timeline (after the inputs): the strip, the state that shows, and what the map view shows of it.
void sdlTimelineCheck() {
    const MapHistory* h = timelineHistory();
    if (!h || !timelineShown()) return void(std::printf("timeline: %s\n", timelineShown() ? "no history" : "hidden"));
    Editor& ed = *gState.ed;
    const size_t units = ed.units().size();
    const auto tiles = ed.terrain().tiles;
    const int at = timelineAt(*h);
    const stardraft::HistoryLook::On past(ed, timelineLook());
    size_t other = 0;
    for (size_t i = 0; i < tiles.size() && i < ed.terrain().tiles.size(); ++i) other += tiles[i] != ed.terrain().tiles[i];
    std::string names;
    for (size_t n = 0; n <= h->size(); ++n)
        if (!h->label(n).empty()) names += (names.empty() ? "" : ", ") + std::to_string(n) + " " + h->label(n);
    const std::string lay = gTimeline.order.tiles.empty() ? "" : ", tile " + std::to_string(gTimeline.laid) + " of " + std::to_string(gTimeline.order.tiles.size());
    std::printf("timeline: %d of %zu, %s, %s%s, %zu units (now %zu), %zu tiles not as now, %dx%d; names: %s\n", at, h->size(), ed.looking() ? "past" : "now",
                gTimeline.playing ? "playing" : "paused", lay.c_str(), ed.units().size(), units, other, ed.width(), ed.height(), names.c_str());
    std::printf("timeline view: %s, borders %s, zoom %.3f\n", gDock.timelineFollow ? gTimelineFollow.on ? "follows" : gTimelineFollow.off ? "left" : "waits" : "stays",
                gTimeline.isom ? "yes" : "no", gState.zoom);
}
