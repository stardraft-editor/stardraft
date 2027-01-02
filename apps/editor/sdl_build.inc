// Build's parts that are this system's (the build itself is core/project_build.inc): the text being typed that goes in
// first, and the workspaces that show repaired files again. Included by main_sdl.cpp after sdl_data.inc.

// A text being typed on a map page goes into the map now (as the Windows program's map_pages.inc mapPageFlush).
void mapPageFlush() {
    if (!gSdlPage.ready || gSdlPage.ed != gState.ed.get()) return;
    sdlMapPageStopTyping();
    if (gSdlPage.strings) gSdlPage.strings->flush();  // (Map data's Strings tab: its text editor)
    if (gSdlPage.est) gSdlPage.est->flush();          // (Map properties' Establishing shot: the page's text)
    if (gSdlPage.kind == kSdlProps) sdlPropsAutoApply();
    else sdlMapPageCommit();
}
// The texts being typed go into their map now (a Save, a quit, a tab switch, Undo): a map page's field and the
// Briefing's text box.
void effectCommitTyping();
void typingFlush() {
    mapPageFlush();
    gSdlBriefing.commitTyping();
    sdlDataCommitEdit();  // (the Data workspace's box and cell: into the tab they were typed in)
    effectCommitTyping();  // (sdl_triggers.inc: a number of an effect)
    gPicturesPane.commit();  // (a picture's control that just moved)
    trigWrite();          // (the triggers' edits: into triggers.json)
}
// The Data workspace's Strings text and number entry (sdl_data.inc).
void stringsCommitEdit() { sdlStringsCommit(); }
bool dataCommitEdit() { return sdlDataCommitEdit(); }

// The repaired .dat files load now: the Data workspace shows them in the same tab and entry (else at its next show).
void buildDataReloaded(int tab, int entry) {
    if (gWorkspace != Workspace::Data) return;
    sdlDataLoad();
    if (tab >= 0 && tab < dataTabCount()) {
        sdlDataShowTab(tab);
        sdlDataSelect(entry);
    }
    sdlDataRebuildList();
    sdlDataRepaint();
}

// The repaired triggers.json loads now: the Triggers workspace's tree shows it (as the Windows program does). A euddraft
// error in the triggers' code selects its block with the core's trigShowBuildError (core/views_triggers_help.inc).
void buildTriggersReloaded() { trigRefreshTree({1}); }

// --build in a snapshot: Build (Ctrl+B) when this computer has euddraft (a test run never downloads it), then frames
// until the build ends; the output says the result (a failed build: "(WRONG)"), and the Log has euddraft's lines.
// --gamestop <text>,<code>: StarCraft stopped with the EUD error <code> at the first line of the triggers' code with <text>.
void sdlGameStopShot(const std::string& arg) {
    EudProject* pr = activeProject();
    const size_t comma = arg.rfind(',');
    if (!pr || comma == std::string::npos) return;
    trigLoadSet();
    std::vector<TriggerIssue> issues;
    std::vector<TriggerCodeLine> lines;
    const std::string code = trigGeneratedCode(issues, &lines);
    trigKeepCodeMap(*pr, gTE.set, lines);
    const size_t at = code.find(arg.substr(0, comma));
    if (at == std::string::npos) return void(std::printf("gamestop: no such line (WRONG)\n"));
    stardraft::gamewatch::Watch::Stop stop;
    stop.code = uint32_t(std::strtoul(arg.c_str() + comma + 1, nullptr, 16));
    const fs::path folder = pr->folder() / "generated";
    stop.lines = {{folder / "sdlib.eps", "sd_tech", 12}, {folder / "triggers.eps", "t_x", 1 + int(std::count(code.begin(), code.begin() + std::ptrdiff_t(at), '\n'))}};
    gameWatchShow(stop, pr->folder());
}
void sdlBuildShot() {
    if (!euddraft::find({})) return void(std::printf("build: skipped (no euddraft on this computer)\n"));
    gBuildResult = -1;
    command(ID_PROJ_COMPILE);
    if (!gBuilding) return void(std::printf("build: did not start: %s (WRONG)\n", narrow(gState.message).c_str()));
    const auto start = std::chrono::steady_clock::now();
    while (gBuilding && std::chrono::steady_clock::now() - start < std::chrono::minutes(5)) {
        runPosted();
        SDL_Delay(50);
    }
    runPosted();
    if (gBuilding) return void(std::printf("build: still running after 5 minutes (WRONG)\n"));
    std::printf("build: %s: %s\n", gBuildResult == 1 ? "built (yes)" : "failed (WRONG)", narrow(gState.message).c_str());
}
