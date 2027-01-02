// The open project's effect pictures (portable, core.inc; stardraft/effect_picture.h): PNG and GIF files that the map
// shows with the game's effects. The list and its undo steps are core/media_model.inc's. A picture's dots are made on a
// worker, one picture at a time, whenever they do not fit its settings: a change needs no command of its own. The result
// goes into the project (writePictureDots), and Build takes it from there.

struct PictureResult {
    stardraft::EffectPictureSettings settings;  // what the dots were made from
    stardraft::EffectPicture dots;
};
struct PictureJob {
    std::filesystem::path folder;
    std::string file;  // (empty: only the dots' art is read, for pictures that are made already)
    stardraft::EffectPictureSettings settings;
    std::atomic<bool> stop{false};
    std::mutex lock;
    float progress = 0;               // (under the lock, with the next one)
    stardraft::EffectPicture so_far;  // what the preview shows until the dots are ready
    int step = 0;                     // changes with so_far
};
struct PicturesModel {
    const EudProject* project = nullptr;
    std::filesystem::path folder;
    std::map<std::string, std::vector<PictureResult>> results;  // of each file the last few (an undo, or a control moved back, needs no new work)
    std::map<std::string, std::pair<stardraft::EffectPictureSettings, std::string>> failed;  // why a picture could not be made
    std::shared_ptr<stardraft::PictureKit> kit;  // the dots' art; null until the first picture
    uint64_t kitOf = 0;                          // the game's files that it is from (GameData::generation)
    uint64_t kitAsked = 0;                       // the last files that it was read from, also when they do not have the art
    std::map<std::string, stardraft::EffectPictureSettings> asked;  // the settings that a picture's .dots file was read for
    std::map<std::string, stardraft::EffectPictureSettings> saved;  // ... and that it has now
    std::shared_ptr<PictureJob> job;             // the picture that is being made
    std::future<void> worker;
    ~PicturesModel() {
        if (job) job->stop = true;
    }
};
PicturesModel gPictures;
bool hasEffects();     // (core/triggers_model.inc)
void picturesTriggersLoad();  // (the project's effects are known: core/triggers_model.inc)
int effectSprites();   // (the sprites that the effects take, all together: core/triggers_model.inc)
void picturesPageRepaint();  // (core/views_pictures.inc)

// The program ends: the worker too, before the game's files that it reads go.
void picturesShutdown() {
    if (gPictures.job) gPictures.job->stop = true;
    if (gPictures.worker.valid()) gPictures.worker.wait();
}
// Another file has this name now: nothing that is known of the last one is right.
void pictureForget(const std::string& file) {
    gPictures.results.erase(file), gPictures.failed.erase(file), gPictures.asked.erase(file), gPictures.saved.erase(file);
}

PicturesModel& picturesModel() {
    const MediaModel& m = mediaModel();
    if (gPictures.project != m.project || gPictures.folder != m.folder) {
        if (gPictures.job) gPictures.job->stop = true;
        gPictures.results.clear(), gPictures.failed.clear(), gPictures.asked.clear(), gPictures.saved.clear();
        gPictures.project = m.project, gPictures.folder = m.folder;
    }
    return gPictures;
}

// The players whose colors the pictures can have.
int pictureFreePlayers() {
    const AppState& app = appState();
    return app.ed && app.ed->isOpen() ? int(stardraft::pictureColorPlayers(*app.ed, hasEffects()).size()) : 0;
}

// The dots go into the project: Build reads them there.
void pictureSave(const stardraft::ProjectPicture& p, const stardraft::EffectPicture& dots) {
    std::string why;
    gPictures.saved[p.file] = p.settings;
    if (!stardraft::writePictureDots(gPictures.folder, p, dots, why)) setMessage(mediaText(L"Could not save the picture: %s", trMessage(why)));
}
// The dots of a picture with its settings; null: they must be made.
const stardraft::EffectPicture* pictureDots(const stardraft::ProjectPicture& p) {
    PicturesModel& m = picturesModel();
    auto& list = m.results[p.file];
    const bool colors = pictureFreePlayers() > 0;
    for (const PictureResult& r : list)
        if (r.settings == p.settings && (colors || r.dots.colors.empty())) {
            if (const auto s = m.saved.find(p.file); s == m.saved.end() || s->second != p.settings) pictureSave(p, r.dots);  // (an undo: the file has other ones)
            return &r.dots;
        }
    PictureResult r{p.settings, {}};
    std::string why;
    // (asked at each paint: one look at the file for each settings)
    if (const auto it = m.asked.find(p.file); it != m.asked.end() && it->second == p.settings) return nullptr;
    m.asked[p.file] = p.settings;
    if (!stardraft::readPictureDots(m.folder, p, r.dots, why) || (!colors && !r.dots.colors.empty())) return nullptr;
    m.saved[p.file] = p.settings;
    list.push_back(std::move(r));
    return &list.back().dots;
}
// The last dots of a picture, whatever their settings: what the preview shows until the new ones come.
const stardraft::EffectPicture* pictureLastDots(const std::string& file) {
    const auto& r = picturesModel().results;
    const auto it = r.find(file);
    return it == r.end() || it->second.empty() ? nullptr : &it->second.back().dots;
}
std::string pictureError(const stardraft::ProjectPicture& p) {
    const auto it = picturesModel().failed.find(p.file);
    return it != picturesModel().failed.end() && it->second.first == p.settings ? it->second.second : std::string();
}
extern stardraft::DrawPlan gTrigDrawings;  // (core/views_triggers_pane.inc)
// The pictures for the plan of the elements (drawing.h).
std::vector<stardraft::DrawMapPicture> picturesToDraw() {
    std::vector<stardraft::DrawMapPicture> out;
    for (const auto& p : projectMedia().pictures) {
        const auto* d = pictureDots(p);
        out.push_back({p.name, d ? int(d->dots.size()) : p.settings.dots, d ? d->width : 0, d ? d->height : 0, d && d->frames.size() == 1});
    }
    return out;
}
// The dots of all pictures that take the game's sprites (a picture that is not made yet: what its settings let it have).
int picturesDotCount(const std::string& without = {}) {
    int n = 0;
    for (const auto& p : projectMedia().pictures) {
        if (p.file == without || gTrigDrawings.fixedPictures.count(p.name)) continue;
        const auto* d = pictureDots(p);
        n += d ? int(d->dots.size()) : p.settings.dots;
    }
    return n;
}

// The dots that all pictures can have together: the game's sprites without the map's units and the effects.
int picturesRoom() {
    const AppState& app = appState();
    const int units = app.ed && app.ed->isOpen() ? int(app.ed->units().size()) : 0;
    return std::clamp(stardraft::kEffectSprites - units - effectSprites(), 0, stardraft::kEffectPictureDots);
}

void picturesCheck();
void pictureDone(const std::shared_ptr<PictureJob>& job, bool ok, stardraft::EffectPicture dots, const std::string& error, const std::shared_ptr<stardraft::PictureKit>& kit, uint64_t kitOf) {
    PicturesModel& m = picturesModel();
    if (m.job == job) m.job.reset();
    if (kit && kit->loaded()) m.kit = kit, m.kitOf = kitOf;
    else if (job->stop) m.kitAsked = 0;  // (stopped: it is read again for the next picture or project)
    if (!job->stop && job->folder == m.folder && !job->file.empty()) {
        if (!ok) {
            m.failed[job->file] = {job->settings, error};
        } else {
            m.failed.erase(job->file);
            stardraft::ProjectPicture p;
            p.file = job->file, p.settings = job->settings;
            const auto& list = projectMedia().pictures;
            const bool now = std::any_of(list.begin(), list.end(), [&](const auto& q) { return q.file == p.file && q.settings == p.settings; });
            if (now) pictureSave(p, dots);
            auto& keep = m.results[job->file];
            if (keep.size() >= 6) keep.erase(keep.begin());
            keep.push_back({job->settings, std::move(dots)});
        }
    }
    picturesCheck();
    picturesPageRepaint();
}

// Makes the next picture that has no dots for its settings. Call it after each change of the list; it stops work that no
// picture needs any more. `first`: the file of the picture that the user looks at.
std::string gPictureFirst;
void picturesCheck() {
    picturesTriggersLoad();
    PicturesModel& m = picturesModel();
    const std::vector<stardraft::ProjectPicture>& list = projectMedia().pictures;
    const stardraft::ProjectPicture* next = nullptr;
    for (const auto& p : list) {
        if (pictureDots(p) || !pictureError(p).empty()) continue;
        if (!next || p.file == gPictureFirst) next = &p;
    }
    const GameData& data = shellState().data;
    const uint64_t of = uint64_t(data.generation());
    if (m.job) {
        const PictureJob& j = *m.job;
        if (j.file.empty()) return;
        const bool wanted = std::any_of(list.begin(), list.end(), [&](const auto& p) { return p.file == j.file && p.settings == j.settings; });
        if (!wanted || j.folder != m.folder || (next && next->file == gPictureFirst && j.file != gPictureFirst)) m.job->stop = true;
        return;  // (the next one starts when this one ends)
    }
    // All pictures are made: the preview still needs the art.
    if (!next && (list.empty() || (m.kit && m.kitOf == of) || m.kitAsked == of)) return;
    m.kitAsked = of;
    const auto job = std::make_shared<PictureJob>();
    job->folder = m.folder;
    if (next) job->file = next->file, job->settings = next->settings;
    m.job = job;
    std::vector<uint32_t> given;  // the other pictures' colors: this one can use them too
    for (const auto& p : list)
        if (next && p.file != next->file)
            if (const auto* d = pictureDots(p))
                for (const uint32_t c : d->colors)
                    if (std::find(given.begin(), given.end(), c) == given.end()) given.push_back(c);
    const int players = pictureFreePlayers(), free = std::max(0, players - int(given.size()));
    if (!players) given.clear();
    if (m.kitOf != of) m.kit.reset();
    if (m.worker.valid()) m.worker.wait();  // (it posted its result: it ends now)
    m.worker = std::async(std::launch::async, [job, given, free, kit = m.kit, of, data = &data]() mutable {
        std::string error;
        stardraft::EffectPicture dots;
        bool ok = false;
        try {
            if (!kit) kit = std::make_shared<stardraft::PictureKit>();
            std::string bytes;
            stardraft::PictureFrames frames;
            if ((!kit->loaded() && !kit->load(*data, error, &job->stop)) || job->file.empty()) {
            } else if (!mediaReadFile(job->folder / std::filesystem::path(std::u8string(job->file.begin(), job->file.end())), bytes)) {
                error = "the file is not in the project folder";
            } else if (stardraft::decodePictureFrames(bytes, frames, error)) {
                int cycles = 1;
                frames = stardraft::preparePicture(frames, job->settings, cycles);
                ok = stardraft::convertPicture(*kit, frames, cycles, job->settings, given, free, [&](float at, const stardraft::EffectPicture& so) {
                    {
                        const std::lock_guard hold(job->lock);
                        job->progress = at;
                        if (!so.empty()) job->so_far = so, ++job->step;
                    }
                    return !job->stop;
                }, dots, error);
            }
        } catch (const std::exception& e) {  // (no memory for a very large picture)
            ok = false, error = e.what();
        }
        shellPost([job, ok, dots = std::move(dots), error, kit, of]() mutable { pictureDone(job, ok, std::move(dots), error, kit, of); });
    });
    picturesPageRepaint();
}

// --- The edits -----------------------------------------------------------------------------------------------------------

// PNG and GIF files as pictures: copied into pictures/, as one undo step. Returns the files added.
std::vector<std::string> mediaAddPictures(const std::vector<std::filesystem::path>& files) {
    MediaModel& m = mediaModel();
    if (!m.project) return setMessage(L"Open an EUD project first: the pictures go into the project"), std::vector<std::string>{};
    if (!mediaCanEdit()) return {};
    picturesTriggersLoad();
    stardraft::ProjectMedia next = m.media;
    std::set<std::string> added, copies;
    std::vector<std::string> out;
    std::set<std::string> taken = mediaFiles(next);
    int left = picturesRoom() - picturesDotCount();
    for (const std::filesystem::path& f : files) {
        std::string bytes, why;
        stardraft::PictureFrames frames;
        if (!mediaReadFile(f, bytes) || !stardraft::decodePictureFrames(bytes, frames, why)) {
            setMessage(mediaText(L"Could not read the picture %s", f.filename().wstring()));
            continue;
        }
        const std::string file = mediaFreeFile("pictures", f, taken);
        if (!mediaWriteFile(mediaPath(file), bytes)) {
            setMessage(mediaText(L"Could not write %s", widen(file)));
            continue;
        }
        taken.insert(file), pictureForget(file);
        stardraft::ProjectPicture p{next.freePictureName(mediaStem(f)), file, {}};
        p.settings.dots = std::clamp(left / 50 * 50, 200, p.settings.dots);  // (what the other pictures leave)
        left -= p.settings.dots;
        added.insert(file), added.insert(stardraft::pictureDotsFile(p));
        copies.insert(file);
        next.pictures.push_back(std::move(p));
        out.push_back(file);
    }
    if (out.empty()) return out;
    if (!mediaEdit(out.size() == 1 ? L"Add picture" : L"Add pictures", next, added)) {
        std::error_code ec;
        for (const std::string& f : copies) std::filesystem::remove(mediaPath(f), ec);  // (refused: the copies go)
        return {};
    }
    setMessage(out.size() == 1 ? mediaText(L"Added the picture %s", widen(next.pictures.back().name)) : mediaCountText(L"Added %d pictures", out.size()));
    gPictureFirst = out.front();
    picturesCheck();
    return out;
}

// A new name, as one undo step with the blocks that name the picture.
bool mediaRenamePicture(size_t i, const std::string& name) {
    MediaModel& m = mediaModel();
    stardraft::ProjectMedia next = m.media;
    if (i >= next.pictures.size() || name.empty() || next.pictures[i].name == name) return false;
    const auto lower = [](const std::string& a) {
        std::wstring x = widen(a);
        std::transform(x.begin(), x.end(), x.begin(), ::towlower);
        return x;
    };
    for (size_t k = 0; k < next.pictures.size(); ++k)
        if (k != i && lower(next.pictures[k].name) == lower(name)) return setMessage(L"A picture of that name is in the project already"), false;
    const std::string old = std::exchange(next.pictures[i].name, name);
    if (!mediaEdit(L"Rename picture", next)) return false;
    m.undo.back().renamedFrom = old, m.undo.back().renamedTo = name, m.undo.back().renamedType = "Picture";
    trigRenameMedia("Picture", old, name);
    setMessage(mediaText(L"Renamed the picture to %s", widen(name)));
    return true;
}
bool mediaRemovePicture(size_t i) {
    stardraft::ProjectMedia next = mediaModel().media;
    if (i >= next.pictures.size()) return false;
    const std::string name = next.pictures[i].name;
    next.pictures.erase(next.pictures.begin() + std::ptrdiff_t(i));
    if (!mediaEdit(L"Remove picture", next)) return false;
    setMessage(mediaText(L"Removed the picture %s", widen(name)));
    picturesCheck();
    return true;
}
bool mediaChangePicture(const std::string& file, const stardraft::EffectPictureSettings& settings) {
    stardraft::ProjectMedia next = mediaModel().media;
    for (auto& p : next.pictures) {
        if (p.file != file) continue;
        if (p.settings == settings) return true;
        p.settings = settings;
        if (!mediaEdit(L"Change picture", next)) return false;
        picturesCheck();
        return true;
    }
    return false;
}
