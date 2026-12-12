// The SC:R Enhanced page (portable, core.inc after scr_enhanced.inc): the rail's SC:R Enhanced item
// (Workspace::ScrEnhanced), while the plugin is on and a map is open (scrEnhancedPageOn). As the Project page
// (views_project.inc): a title (the kind of script project, and a TypeScript project's build), then sections of rows (a
// label, a value, buttons at the right):
//   Script folder      Folder: the linked folder (relative to the map) or None; Link a script folder…, New JavaScript
//                      project…, New TypeScript project…; with a folder, Open folder and Remove the link (to link
//                      another folder, remove the link first). Main script (Open); a TypeScript project's Build
//                      (kWarn when tsc did not build it, or a .ts changed after)
//   Run configuration  Game: Use Map Settings or Melee (the map's link file keeps it: scrEnhancedSetMelee); Scripts:
//                      Check, Run (Primary), Run with DevTools, with their icons (the other buttons have none, as the
//                      Project page's); while a run with DevTools runs, Open the inspect page and Copy the DevTools
//                      address
//   Export             Kind: Automatic, Enhanced only or Compatible, and Export…
// The buttons run the commands of their ids (core/scr_enhanced.inc), gray when those cannot run. The map's assets come
// here later.

void command(int id);  // (the command of the id, as a shortcut or --command runs it)

class ScrEnhancedPage final : public draw::View {
public:
    ScrEnhancedPage() {
        using stardraft::kit::Tone;
        struct B {
            stardraft::kit::Button* b;
            const wchar_t* text;
            const wchar_t* tip;
            int id;
            int icon;
        };
        for (const B& b : {B{&link_, L"Link a script folder\x2026", L"Link the map to a script folder or a TypeScript project", ID_SCRENHANCED_LINK, -1},
                           B{&newJs_, L"New JavaScript project\x2026", L"Make a JavaScript project in an empty folder, and link the map to it", ID_SCRENHANCED_NEWJS, -1},
                           B{&newTs_, L"New TypeScript project\x2026", L"Make a TypeScript project in an empty folder, and link the map to it", ID_SCRENHANCED_NEWTS, -1},
                           B{&openFolder_, L"Open folder", L"The script folder in the system's file manager", ID_SCRENHANCED_OPENFOLDER, -1},
                           B{&openMain_, L"Open it", L"The main script in the system's program for it", ID_SCRENHANCED_OPENMAIN, -1},
                           B{&check_, L"Check", L"Check the scripts (the Log shows the problems)", ID_SCRENHANCED_CHECK, int(UiIcon::Check)},
                           B{&run_, L"Run", L"The map as it is now in SC:R Enhanced, with its scripts", ID_SCRENHANCED_RUN, int(UiIcon::Play)},
                           B{&devtools_, L"Run with DevTools", L"The same, with DevTools open on the scripts", ID_SCRENHANCED_RUNDEVTOOLS, int(UiIcon::Debug)},
                           B{&inspect_, L"Open the inspect page", L"The browser's inspect page, when DevTools did not open", ID_SCRENHANCED_INSPECTPAGE, -1},
                           B{&copyUrl_, L"Copy the DevTools address", L"Paste it into the address bar of your browser", ID_SCRENHANCED_COPYURL, -1}}) {
            b.b->setText(b.text), b.b->setTip(b.tip), b.b->setIcon(b.icon);
            const int id = b.id;
            b.b->onClick = [id] { command(id); };
            add(*b.b, {0, 0, 0, 0});
        }
        unlink_.setText(L"Remove the link"), unlink_.setTip(L"The map has no script folder after this (the folder stays)");
        unlink_.setTone(Tone::Quiet);
        unlink_.onClick = [] {
            if (const fs::path map = scrEnhancedMapFile(); !map.empty() && scrEnhancedLinkFolder(map, {})) setMessage(L"Removed the link to the script folder");
        };
        add(unlink_, {0, 0, 0, 0});
        run_.setTone(Tone::Primary);
        inspect_.setTone(Tone::Quiet), copyUrl_.setTone(Tone::Quiet);
        mode_.setItems({{tr(L"Use Map Settings"), -1, -1}, {tr(L"Melee"), -1, -1}});
        mode_.setTip(L"How Run starts the map: a Use Map Settings game, or a melee game against a computer");
        mode_.wheelSteps = false;
        mode_.onChange = [](int i) { scrEnhancedSetMelee(i == 1); };
        add(mode_, {0, 0, 0, 0});
        exportKind_.setItems({{tr(L"Automatic"), -1, -1}, {tr(L"Enhanced only (.sce)"), -1, -1}, {tr(L"Compatible (.scx, .scm)"), -1, -1}});
        exportKind_.setValue(0);
        exportKind_.setTip(L"Automatic: the tool selects .sce for a map that plays only in SC:R Enhanced, else the map's own kind");
        exportKind_.wheelSteps = false;
        add(exportKind_, {0, 0, 0, 0});
        export_.setText(L"Export\x2026"), export_.setTip(L"The map with its scripts, in a file that you select");
        export_.onClick = [this] { command(ID_SCRENHANCED_EXPORT + std::max(0, exportKind_.value())); };
        add(export_, {0, 0, 0, 0});
    }

    // The page shows (setWorkspace): the TypeScript build is read again at once.
    void shown() { buildAt_ = {}, invalidate(); }

    // As the Project page: a title, sections, rows of a label, a value and buttons at the right; it scrolls.
    void paint(draw::Canvas& c) override {
        namespace kit = stardraft::kit;
        const int w = width(), h = height();
        c.fill({0, 0, w, h}, kBg);
        const int x0 = scale(18), labelW = scale(170), rowH = scale(32), headH = scale(kit::kRowH), bh = scale(kit::kButtonH),
                  fh = scale(kit::kFieldH), gap = scale(kit::kButtonGap), fieldW = scale(240);
        const int colRight = std::min(w - x0, x0 + scale(1000));
        const fs::path map = scrEnhancedMapFile();
        const se::Link link = scrEnhancedLinkOf(map);
        se::ScriptProject project;
        std::string problem;
        const bool linked = !link.folder.empty(), ok = linked && se::readScriptProject(link.folder, project, problem);
        for (kit::Button* b : {&link_, &newJs_, &newTs_, &openFolder_, &openMain_, &unlink_, &check_, &run_, &devtools_, &inspect_, &copyUrl_, &export_}) {
            b->setVisible(false);
            if (b != &unlink_ && b != &export_) b->setEnabled(scrEnhancedEnabled(idOf(b)));
        }
        unlink_.setEnabled(linked && gScrEnhancedToolRuns == 0);
        export_.setEnabled(scrEnhancedEnabled(ID_SCRENHANCED_EXPORT));

        int y = scale(16) - scroll_;
        // The row's buttons, shown at its right; returns the x before the first.
        auto rightButtons = [&](std::initializer_list<kit::Button*> buttons) {
            int bx = colRight;
            for (auto it = std::rbegin(buttons); it != std::rend(buttons); ++it) {
                const int bw = (*it)->preferredWidth(c);
                (*it)->setFrame({bx - bw, y + (rowH - bh) / 2, bx, y + (rowH + bh) / 2}), (*it)->setVisible(true);
                bx -= bw + gap;
            }
            return bx;
        };
        // A row: its label, a value (dim, or `color`), and buttons at the right.
        auto row = [&](const wchar_t* label, const std::wstring& text, draw::Color color, std::initializer_list<kit::Button*> buttons) {
            c.text({x0, y, x0 + labelW, y + rowH}, tr(label), kDim, draw::kMiddle | draw::kEllipsis);
            const int bx = rightButtons(buttons);
            c.text({x0 + labelW, y, bx - scale(8), y + rowH}, text, color, draw::kPathEllipsis | draw::kMiddle);
            y += rowH + scale(4);
        };
        // A row of buttons from the value's column.
        auto buttonRow = [&](const wchar_t* label, std::initializer_list<kit::Button*> buttons) {
            c.text({x0, y, x0 + labelW, y + rowH}, tr(label), kDim, draw::kMiddle | draw::kEllipsis);
            int bx = x0 + labelW;
            for (kit::Button* b : buttons) {
                const int bw = b->preferredWidth(c);
                b->setFrame({bx, y + (rowH - bh) / 2, bx + bw, y + (rowH + bh) / 2}), b->setVisible(true);
                bx += bw + gap;
            }
            y += rowH + scale(4);
        };
        // A row with a dropdown in the value's column, and buttons at the right.
        auto dropdownRow = [&](const wchar_t* label, kit::Dropdown& d, bool enabled, std::initializer_list<kit::Button*> buttons) {
            kitpaint::drawFieldLabel(c, {x0, y, x0 + labelW, y + rowH}, tr(label), false, enabled);
            d.setEnabled(enabled);
            d.setFrame({x0 + labelW, y + (rowH - fh) / 2, x0 + labelW + fieldW, y + (rowH + fh) / 2});
            rightButtons(buttons);
            y += rowH + scale(4);
        };

        // The TypeScript build (it reads the folders: not on each paint).
        se::Build build = se::Build::Built;
        if (ok && project.typeScript) {
            const auto now = std::chrono::steady_clock::now();
            if (project.folder != buildFolder_ || now - buildAt_ > std::chrono::seconds(2))
                build_ = se::typeScriptBuild(project), buildFolder_ = project.folder, buildAt_ = now;
            build = build_;
        }

        // The title: the plugin, and the map's script project.
        std::wstring sub = tr(L"No script folder");
        if (ok) {
            sub = tr(project.typeScript ? L"TypeScript project" : L"JavaScript project");
            if (project.typeScript)
                sub += std::wstring(L"  \x00B7  ") + tr(build == se::Build::NotBuilt ? L"not built" : build == se::Build::Older ? L"changed after the last build" : L"built");
        } else if (linked) {
            sub = tr(L"The script folder has a problem");
        }
        y = kitpaint::drawTitle(c, x0, y, colRight, {}, false, UiIcon{}, tr(L"SC:R Enhanced"), sub, false).next;

        // Script folder: the folder (relative to the map's folder) or None, its main script and its build.
        y = kitpaint::drawSectionHeader(c, x0, colRight, y, headH, L"Script folder");
        if (map.empty()) {
            row(L"Folder", tr(L"Save the map first (File > Save as)."), kDim, {});
        } else if (!linked) {
            row(L"Folder", tr(L"None"), kDim, {&link_, &newJs_, &newTs_});
        } else {
            row(L"Folder", relativePath(map, link.folder), kDim, {&openFolder_, &unlink_});
            if (!ok) row(L"Problem", widen(problem), kWarn, {});
        }
        if (ok) {
            row(L"Main script", relativePath(map, project.mainFile), kDim, {&openMain_});
            if (project.typeScript)
                row(L"Build", tr(build == se::Build::NotBuilt ? L"Not built: build it with tsc" : build == se::Build::Older ? L"Changed after the last build: build it again with tsc" : L"Built"),
                    build == se::Build::Built ? kDim : kWarn, {});
        }
        y += scale(12);

        // Run configuration: how Run starts the map, then the commands that check and run it.
        y = kitpaint::drawSectionHeader(c, x0, colRight, y, headH, L"Run configuration");
        mode_.setValue(link.melee ? 1 : 0);
        dropdownRow(L"Game", mode_, !map.empty(), {});
        if (gScrEnhancedDevtoolsRuns) buttonRow(L"Scripts", {&check_, &run_, &devtools_, &inspect_, &copyUrl_});
        else buttonRow(L"Scripts", {&check_, &run_, &devtools_});
        y += scale(12);

        // Export: the map with its scripts, in a file of the kind that is selected.
        y = kitpaint::drawSectionHeader(c, x0, colRight, y, headH, L"Export");
        dropdownRow(L"Kind", exportKind_, ok, {&export_});

        contentH_ = y + scroll_;
        if (const int most = std::max(0, contentH_ - h); scroll_ > most) scroll_ = most, invalidate();  // a taller window: no scroll is left
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind != draw::MouseKind::Wheel) return false;
        const int s = std::clamp(scroll_ - int(draw::wheelDistance(e, float(scale(32) * 3))), 0, std::max(0, contentH_ - height()));
        if (s != scroll_) scroll_ = s, invalidate();
        return true;
    }

private:
    // A path relative to the map's folder (with /), or the full path on another drive.
    static std::wstring relativePath(const fs::path& map, const fs::path& path) {
        std::error_code ec;
        const fs::path rel = fs::relative(path, map.parent_path(), ec);
        return (ec || rel.empty() ? path : rel).generic_wstring();
    }

    int idOf(const stardraft::kit::Button* b) const {
        return b == &link_ ? ID_SCRENHANCED_LINK : b == &newJs_ ? ID_SCRENHANCED_NEWJS : b == &newTs_ ? ID_SCRENHANCED_NEWTS
             : b == &openFolder_ ? ID_SCRENHANCED_OPENFOLDER
             : b == &openMain_   ? ID_SCRENHANCED_OPENMAIN
             : b == &check_      ? ID_SCRENHANCED_CHECK
             : b == &run_        ? ID_SCRENHANCED_RUN
             : b == &devtools_   ? ID_SCRENHANCED_RUNDEVTOOLS
             : b == &inspect_    ? ID_SCRENHANCED_INSPECTPAGE
                                 : ID_SCRENHANCED_COPYURL;
    }

    stardraft::kit::Button link_, newJs_, newTs_, openFolder_, openMain_, unlink_, check_, run_, devtools_, inspect_, copyUrl_, export_;
    stardraft::kit::Dropdown mode_, exportKind_;
    se::Build build_ = se::Build::Built;  // (the TypeScript build, read at most every 2 seconds)
    fs::path buildFolder_;
    std::chrono::steady_clock::time_point buildAt_{};
    int scroll_ = 0, contentH_ = 0;
};
ScrEnhancedPage gScrEnhancedPage;
