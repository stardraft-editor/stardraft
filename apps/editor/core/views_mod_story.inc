// The story text of a mission as the player sees it before the mission (docs/spec/game-mods.md SCR-200), a part of the Campaign page
// (views_mod_campaign.inc): the pages beside each other, the selected one as a picture with its text, and its settings.
// The model is stardraft/mission_story.h. Workers read the pictures and videos, and put the user's own files into the mod.

void modSoundPlay(const std::string& key, const Bytes& b);  // (sdl_mod_files.inc: plays it, or stops it when it plays)
bool modSoundPlays(const std::string& key);

struct ModStoryArt {  // a picture or a video of a page: small, and large for the selected page
    draw::Bitmap thumb, large;
    std::string from;  // the file that it is of, with its time
    int rev = -1;      // modStoryRev when it was read
    bool asked = false, missing = false;
};
struct ModStoryVideo {  // a video that plays: a worker reads the pictures that come next, and waits when there are enough
    static constexpr size_t kAhead = 24;
    std::mutex lock;
    std::condition_variable room;
    std::deque<std::vector<uint8_t>> pictures;
    size_t first = 0;  // the number of the first one
    int width = 0, height = 0;
    double fps = 10;
    bool end = false, stopped = false, begun = false;
    std::chrono::steady_clock::time_point started;
    void stop() {
        std::lock_guard g(lock);
        stopped = true, room.notify_all();
    }
};
struct ModStoryState {
    struct Job {
        std::string key, value, had, language;
        bool video = false, sd = false, large = false;
    };
    fs::path folder;
    std::map<std::string, ModStoryArt> art;
    std::vector<Job> jobs;
    bool working = false;
    std::wstring adding;  // a file of the user's goes into the mod: what shows (empty: none)
    std::string video;    // the video that plays (its value; `videoOf`: with its mod and scale), and its pictures
    std::string videoOf;
    bool decoding = false;  // (one at a time)
    std::shared_ptr<ModStoryVideo> play;
    std::future<void> worker, adder, player;
};
ModStoryState gModStory;
int modStoryRev() { return gModFiles.rev + gModCampaign.seen; }  // (a change made here, and one that was seen in the folder)
draw::View* gModTilePick = nullptr;  // the tiles to pick from, while they are open

void modStoryWait() {
    if (gModStory.play) gModStory.play->stop();
    for (auto* f : {&gModStory.worker, &gModStory.adder, &gModStory.player})
        if (f->valid()) f->wait();
}
void modStoryRepaint() {
    modFilesRepaint();
    if (gModTilePick) gModTilePick->invalidate();
}
void modStoryBitmap(draw::Bitmap& to, const stardraft::ArtPicture& p) {
    to.resize(p.width, p.height);
    if (!p.empty()) std::memcpy(to.pixels(), p.rgba.data(), size_t(p.width) * size_t(p.height) * 4);
    to.opaque = true, to.changed();
}
// A video on a screen of 4:3: all of it, with black above and under it.
stardraft::ArtPicture modStoryWhole(const stardraft::ArtPicture& p, int width) {
    const int height = width * 3 / 4;
    stardraft::ArtPicture out = stardraft::ArtPicture::blank(width, height);
    for (size_t i = 3; i < out.rgba.size(); i += 4) out.rgba[i] = 255;
    if (p.empty()) return out;
    const double k = std::min(double(width) / p.width, double(height) / p.height);
    const auto part = stardraft::resizedPicture(p, std::clamp(int(p.width * k), 1, width), std::clamp(int(p.height * k), 1, height));
    for (int y = 0; y < part.height; ++y) std::copy_n(part.at(0, y), size_t(part.width) * 4, out.at((width - part.width) / 2, (height - part.height) / 2 + y));
    return out;
}
bool modStoryRead(const GameData& data, const stardraft::ModFolderFiles& files, const stardraft::StoryFile& f, Bytes& b, std::string& error) {
    bool mod = false;
    return f.mod ? files.read(f.name, b, mod, error) : data.readFileOffThread(f.name, b, error);
}
// The next picture that a page needs, on a worker.
void modStoryWork() {
    ModStoryState& s = gModStory;
    if (s.working || s.jobs.empty()) return;
    const ModStoryState::Job job = s.jobs.front();
    s.jobs.erase(s.jobs.begin()), s.working = true;
    s.worker = std::async(std::launch::async, [job, folder = s.folder, rev = modStoryRev(), data = &shellState().data] {
        auto thumb = std::make_shared<stardraft::ArtPicture>(), large = std::make_shared<stardraft::ArtPicture>();
        std::string from;
        bool same = false;
        try {
            const stardraft::ModFolderFiles files(*data, folder);
            stardraft::StoryFile f;
            std::string error;
            if (stardraft::storyFile(*data, files, job.value, job.sd, f, job.language)) {
                std::error_code ec;
                from = (f.mod ? "mod:" + std::to_string(static_cast<long long>(fs::last_write_time(files.file(f.name), ec).time_since_epoch().count())) + ":" : "game:") + f.name;
                Bytes b;
                stardraft::GameFilePicture p;
                same = from == job.had;
                if (!same && modStoryRead(*data, files, f, b, error)) {
                    constexpr int kLarge = 960, kThumb = 192;
                    if (job.video) {
                        // (it can start in black, or flash in white: the picture with the most contrast of its first ones)
                        stardraft::PortraitVideo v;
                        if (stardraft::decodeWebm(b, v, error, size_t(960 * 540 * 4) * 24, false, kLarge)) {
                            size_t best = 0;
                            double most = -1;
                            for (size_t k = 0; k < v.frames.size(); ++k) {
                                double sum = 0, squares = 0, n = 0;
                                for (size_t i = 0; i + 2 < v.frames[k].size(); i += 68, ++n) {
                                    const double light = v.frames[k][i] + v.frames[k][i + 1] + v.frames[k][i + 2];
                                    sum += light, squares += light * light;
                                }
                                if (const double contrast = n > 0 ? squares / n - sum / n * (sum / n) : 0; contrast * double(k + 1) > most) most = contrast * double(k + 1), best = k;  // (a later one is past the transition)
                            }
                            *large = modStoryWhole({v.width, v.height, std::move(v.frames[best])}, kLarge);
                        }
                    } else if (stardraft::gameFilePicture(*data, f.name, b, 0, 0, p, error)) {
                        *large = stardraft::storyView(p.picture, kLarge);
                    }
                    *thumb = stardraft::resizedPicture(*large, kThumb, kThumb * 3 / 4);
                }
            }
        } catch (const std::exception&) {  // (a damaged file)
            *thumb = {}, *large = {};
        }
        shellPost([job, folder, rev, from, same, thumb, large] {
            ModStoryState& s = gModStory;
            s.working = false;
            if (s.folder == folder) {
                ModStoryArt& a = s.art[job.key];
                a.asked = false, a.rev = rev;
                if (!same) {
                    a.from = from, a.missing = thumb->empty();
                    modStoryBitmap(a.thumb, *thumb);
                    if (job.large) modStoryBitmap(a.large, *large);
                    else a.large = draw::Bitmap();
                }
            }
            modStoryWork(), modStoryRepaint();
        });
    });
}
std::string modStoryKey(const std::string& value, bool sd) { return (sd ? "SD " : "HD ") + gModCampaign.language + " " + modFileLower(value); }
ModStoryArt& modStoryArt(const std::string& value, bool video, bool sd, bool large) {
    ModStoryState& s = gModStory;
    if (s.folder != gModCampaign.folder) s.art.clear(), s.jobs.clear(), s.video.clear(), s.play ? s.play->stop() : void(), s.play.reset(), s.folder = gModCampaign.folder;
    const std::string key = modStoryKey(value, sd);
    ModStoryArt& a = s.art[key];
    const bool more = large && !a.missing && a.large.width() == 0;
    if (more && a.asked)  // (it waits for its turn as a small one: it goes first now)
        for (size_t i = 0; i < s.jobs.size(); ++i)
            if (s.jobs[i].key == key && !s.jobs[i].large) {
                s.jobs[i].large = true, s.jobs[i].had.clear();
                std::rotate(s.jobs.begin(), s.jobs.begin() + long(i), s.jobs.begin() + long(i) + 1);
                break;
            }
    if (a.asked || value.empty() || (a.rev == modStoryRev() && !more)) return a;
    a.asked = true;
    s.jobs.insert(large ? s.jobs.begin() : s.jobs.end(), {key, value, more ? std::string() : a.from, gModCampaign.language, video, sd, large || a.large.width() > 0});
    return modStoryWork(), a;
}
// Another mission shows: the pictures of the one before it, which were not read yet, do not come first.
void modStoryDropJobs() {
    for (const auto& j : gModStory.jobs) gModStory.art[j.key].asked = false;
    gModStory.jobs.clear();
}
// The large pictures of the pages that do not show any more (a few MB each).
void modStoryDropLarge(const std::string& value, bool sd) {
    const std::string key = modStoryKey(value, sd);
    for (auto& [k, a] : gModStory.art)
        if (k != key && !a.asked) a.large = draw::Bitmap();
}

// --- What the settings are called -----------------------------------------------------------------------------------------------
std::wstring modStoryStem(const std::string& value) {
    const size_t at = value.find_last_of('\\') + 1, dot = value.find_last_of('.');
    return widen(value.substr(at, dot == std::string::npos || dot < at ? std::string::npos : dot - at));
}
std::wstring modStoryPictureName(const std::string& value) {
    const std::string n = modFileLower(value);
    if (n.starts_with("glue\\pal") && n.ends_with("\\blank.pcx")) return tr(L"Black");
    static const std::tuple<const char*, const wchar_t*, const wchar_t*> kNames[] = {
        {"terran", L"Terran ", L""}, {"zerg", L"Zerg ", L""}, {"protoss", L"Protoss ", L""}, {"xterran", L"Terran ", L"Brood War"}, {"xzerg", L"Zerg ", L"Brood War"}, {"xprotos", L"Protoss ", L"Brood War"}};
    const std::wstring stem = modStoryStem(n);
    if (n.starts_with("glue\\pal") && !stem.empty())
        for (const auto& [name, race, game] : kNames)
            if (stem.size() == std::strlen(name) + 1 && stem.starts_with(widen(name))) return tr(race) + std::wstring(1, wchar_t(stem.back() - L'a' + L'A')) + (*game ? std::wstring(L" \x2022 ") + game : std::wstring());
    return modStoryStem(value);
}
const std::vector<std::pair<const char*, const wchar_t*>>& modStoryPlaces() {
    static const std::vector<std::pair<const char*, const wchar_t*>> kPlaces = {{"SCREENLEFT", L"Left"}, {"SCREENRIGHT", L"Right"}, {"SCREENTOP", L"Top"}, {"SCREENBOTTOM", L"Bottom"}, {"SCREENCENTER", L"Center"}, {"SCREENLOWERLEFT", L"Lower left"}, {"TEXTBOX", L"Text box"}};
    return kPlaces;
}
draw::Color modStoryRgb(uint32_t rgb) { return draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)); }
uint32_t modStoryFont(const std::string& value) {
    const auto it = gModCampaign.colors.find(modFileLower(value.empty() ? stardraft::MissionStory::kFont : value));
    return it == gModCampaign.colors.end() ? 0xA4B4F8 : it->second;
}
// A time of the file (thousandths of a second) in seconds.
std::string modStorySeconds(const std::string& ms) {
    std::string t = ms;
    if (t.empty() || t.find_first_not_of("0123456789") != std::string::npos || t.size() > 9) return t;
    while (t.size() < 4) t.insert(t.begin(), '0');
    t.insert(t.size() - 3, ".");
    while (t.back() == '0') t.pop_back();
    if (t.back() == '.') t.pop_back();
    while (t.size() > 1 && t[0] == '0' && t[1] != '.') t.erase(0, 1);
    return t;
}
bool modStoryMilliseconds(const std::string& seconds, std::string& ms) {
    const size_t dot = seconds.find('.');
    std::string whole = seconds.substr(0, dot), part = dot == std::string::npos ? "" : seconds.substr(dot + 1);
    if ((whole + part).empty() || (whole + part).find_first_not_of("0123456789") != std::string::npos || whole.size() > 5 || part.size() > 3) return false;
    part.resize(3, '0');
    return ms = std::to_string(std::stoll("0" + whole + part)), true;
}

// --- Tiles to pick from: pictures, or colors --------------------------------------------------------------------------------------
class ModTilePick final : public draw::View {
public:
    struct Tile {
        std::string value;
        std::wstring label;
        int color = -1;      // 0xRRGGBB; -1: the picture `value`
        bool mod = false;
        bool browse = false;  // the user's own file
    };
    ModTilePick(std::vector<Tile> tiles, const std::string& current, bool sd) : tiles_(std::move(tiles)), current_(modFileLower(current)), sd_(sd) {
        colors_ = !tiles_.empty() && tiles_[0].color >= 0;
        if (colors_ && tiles_.size() > 64) cols_ = 16;  // (all colors of the palette, small)
        for (size_t i = 0; i < tiles_.size(); ++i)
            if (!tiles_[i].browse && modFileLower(tiles_[i].value) == current_) sel_ = int(i);
        bar_.onScroll = [this](int p) { top_ = p, invalidate(); };
        add(bar_, {0, 0, 0, 0});
    }
    bool focusable() const override { return true; }
    draw::Point outerSize() const { return {2 + 2 * pad() + cols_ * tileW() + scale(stardraft::kit::kScrollBarW), 2 + 2 * pad() + std::min(rows(), shownRows()) * tileH()}; }
    const Tile* picked() const { return picked_ >= 0 ? &tiles_[size_t(picked_)] : nullptr; }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        page_ = std::max(1, (height() - 2 * pad()) / tileH());
        if (std::exchange(reveal_, false)) top_ = std::clamp(top_, sel_ / cols_ - page_ + 1, sel_ / cols_);
        top_ = std::clamp(top_, 0, std::max(0, rows() - page_));
        bar_.setVisible(rows() > page_), bar_.setFrame({width() - scale(stardraft::kit::kScrollBarW), 0, width(), height()}), bar_.setRange(rows(), page_), bar_.setPos(top_);
        for (int i = top_ * cols_; i < int(tiles_.size()) && i < (top_ + page_) * cols_; ++i) {
            const Tile& t = tiles_[size_t(i)];
            const draw::Rect r = at(i), p{r.left + scale(gap()), r.top + scale(gap()), r.right - scale(gap()), r.bottom - scale(colors_ ? gap() : 24)};
            kitpaint::drawListRow(c, r, i == sel_, r.contains(mouse_));
            if (t.browse) {
                kitpaint::drawBox(c, p, kCtlDown, kBorder);
                c.icon(p, int(UiIcon::Open), kDim, scale(24));
            } else if (t.color >= 0) {
                kitpaint::drawBox(c, p, modStoryRgb(uint32_t(t.color)), kBorder);
            } else {
                ModStoryArt& a = modStoryArt(t.value, false, sd_, false);
                c.fill(p, draw::rgb(0, 0, 0));
                if (a.thumb.width()) c.bitmap(a.thumb, {0, 0, a.thumb.width(), a.thumb.height()}, p, true);
                c.frame(p, kBorder);
            }
            if (colors_) {
                if (t.mod) kitpaint::drawChangedDot(c, p.right - scale(8), p.top + scale(8));
                continue;
            }
            c.text({p.left, p.bottom, p.right - (t.mod ? scale(12) : 0), r.bottom}, t.label, kitpaint::rowText(i == sel_), draw::kMiddle | draw::kCenter | draw::kEllipsis);
            if (t.mod) kitpaint::drawChangedDot(c, p.right - scale(5), (p.bottom + r.bottom) / 2);
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) return top_ -= int(std::lround(e.wheel)), invalidate(), true;
        if (e.kind == draw::MouseKind::Up && e.button == 0 && down_ >= 0) {
            const int i = std::exchange(down_, -1);
            if (at(i).contains(e.pt)) finish(i);
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0)
            for (int i = top_ * cols_; i < int(tiles_.size()) && i < (top_ + page_) * cols_; ++i)
                if (at(i).contains(e.pt)) down_ = sel_ = i;
        return invalidate(), true;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        const int by = e.key == draw::Key::Left ? -1 : e.key == draw::Key::Right ? 1 : e.key == draw::Key::Up ? -cols_ : e.key == draw::Key::Down ? cols_ : 0;
        if (e.key == draw::Key::Enter && sel_ >= 0) return finish(sel_), true;
        if (!by) return false;
        if (const int to = sel_ + by; to >= 0 && to < int(tiles_.size())) sel_ = to;
        return reveal_ = true, invalidate(), true;
    }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }

private:
    int cols_ = 4;
    std::vector<Tile> tiles_;
    std::string current_;
    stardraft::kit::ScrollBar bar_;
    draw::Point mouse_{-1, -1};
    int sel_ = 0, top_ = 0, page_ = 1, picked_ = -1, down_ = -1;
    bool sd_ = false, colors_ = false, reveal_ = true;
    int gap() const { return cols_ > 4 ? 2 : 4; }
    static int pad() { return scale(6); }
    int tileW() const { return scale(cols_ > 4 ? 28 : colors_ ? 92 : 148); }
    int tileH() const { return cols_ > 4 ? scale(28) : colors_ ? scale(44) : (tileW() - scale(8)) * 3 / 4 + scale(28); }
    int shownRows() const { return cols_ > 4 ? 12 : colors_ ? 6 : 3; }
    int rows() const { return (int(tiles_.size()) + cols_ - 1) / cols_; }
    draw::Rect at(int i) const {
        const int x = pad() + i % cols_ * tileW(), y = pad() + (i / cols_ - top_) * tileH();
        return {x, y, x + tileW(), y + tileH()};
    }
    void finish(int i) { picked_ = i, shellClosePopout(*this); }
};
bool modTilePickShot(std::unique_ptr<ModTilePick>& v, draw::Point at, draw::Point size);  // (sdl_mod_files.inc: a snapshot that shows it)
const ModTilePick::Tile* modTilePickRun(std::unique_ptr<ModTilePick>& v, draw::Point at) {
    const draw::Point size = v->outerSize();
    if (modTilePickShot(v, at, size)) return nullptr;
    gModTilePick = v.get();
    shellRunPopout(*v, at.x, at.y, size.x, size.y, v.get(), nullptr);
    gModTilePick = nullptr, modStoryDropJobs();
    return v->picked();
}

// --- The view -----------------------------------------------------------------------------------------------------------------
class ModStoryView;
ModStoryView* gModStoryView = nullptr;
class ModStoryView final : public draw::View {
    using Part = stardraft::StoryPart;
    using Story = stardraft::MissionStory;

public:
    ModStoryView() {
        field_.setMultiline(true), field_.setWrap(true), field_.setVisible(false);
        field_.onChange = [this] { typed_ = true, invalidate(); };
        field_.onFocusLost = [this] { commit(); };
        field_.onEscape = [this] { typed_ = false, showText(), focus(); };  // (the text as it was)
        add(field_, {0, 0, 0, 0});
        time_.searchable = fade_.searchable = true;
        time_.numberMax = 99999999, fade_.numberMax = 999999;
        time_.numberOf = [](const std::wstring& t) {
            std::string ms, s = narrow(t);
            std::replace(s.begin(), s.end(), ',', '.');
            return modStoryMilliseconds(s, ms) ? std::stoi(ms) : -1;
        };
        time_.numberItem = timeItem, fade_.numberItem = fadeItem;
        time_.onNumber = [this](int n) { pickNumber(Part::Time, n); };
        fade_.onNumber = [this](int n) { pickNumber(Part::Fade, n); };
        for (auto* d : {&time_, &fade_}) {
            d->onChange = [this, d](int i) {
                if (i < 0 || i >= int(d->items().size())) return;
                const int n = d->items()[size_t(i)].number;
                const auto pick = [this, d, n] { pickNumber(d == &time_ ? Part::Time : Part::Fade, n); };
                d->pickedFromList() ? pick() : steps(pick);
            };
            add(*d, {0, 0, 0, 0}), d->setVisible(false);
        }
        gModStoryView = this;
    }
    ~ModStoryView() override { gModStoryView = nullptr; }
    // Edit's commands for the selected page (it has the keyboard after a click on it).
    bool takes(int id) const {
        const int n = int(story_.pages());
        if (!hasFocus() || !shown() || !n) return false;
        return id == ID_EDIT_COPY || id == ID_EDIT_PASTE || id == ID_EDIT_DUPLICATE || ((id == ID_EDIT_CUT || id == ID_EDIT_DELETE) && n > 1);
    }
    void command(int id) {
        if (!takes(id)) return;
        if (id == ID_EDIT_COPY || id == ID_EDIT_CUT) {
            if (!commit()) return;
            host()->setClipboardText(story_.copy(size_t(page_)));
            if (id == ID_EDIT_COPY) setMessage(tr(L"Copied the page"));
        }
        if (id == ID_EDIT_CUT || id == ID_EDIT_DELETE) remove();
        if (id == ID_EDIT_DUPLICATE) duplicate();
        if (id == ID_EDIT_PASTE) {
            const std::string pages = host()->clipboardText();
            if (!Story(Bytes(pages.begin(), pages.end())).pages()) return setMessage(tr(L"The clipboard has no page"));
            change([&, page = size_t(page_)](Story& s, std::string& e) { return s.paste(page, pages, e); }, tr(L"Pasted the page"), page_ + 1);
        }
        invalidate();
    }
    bool focusable() const override { return true; }
    // The text for HD (0) or SD (1).
    void pick(int which) {
        if (which != which_ && commit()) which_ = which, page_ = 0, reveal_ = true, stop(), show();
    }
    void sync() { follow(); }        // (another mission is selected: before the next paint)
    bool typed() const { return typed_; }  // (a text that was refused, and a box said why)

    // The text that was typed goes into the mod.
    bool commit() {
        if (committing_) return true;
        if (!flush()) return false;
        if (!typed_) return true;
        committing_ = true, typed_ = false;
        std::string text = narrow(field_.text()), error;
        std::erase(text, '\r');
        bool ok = true;
        if (text != story_.text(size_t(page_))) {
            const GameData& data = shellState().data;
            const stardraft::ModFolderFiles files(data, of_);
            std::vector<stardraft::CampaignStory> now = stories_;
            if (!std::all_of(now.begin(), now.end(), [&](const auto& s) { return stardraft::campaignStoryFresh(files, s, error); })) {
                if (!follows(text)) return committing_ = false;
                now = stories_, error.clear();
            }
            if (now.size() > 1 && !which_) {  // (the page of the text for SD that has the same words changes too)
                ok = stardraft::campaignSetPage(data, files, texts_, size_t(page_), text, error, lang_);
                if (ok) now = stardraft::campaignStories(data, files, texts_, lang_);
            } else {
                Story s = story_;
                ok = s.setText(size_t(page_), text, error) && stardraft::campaignSetStory(files, now[size_t(which_)], s.bytes(), error);
            }
            if (ok) take(std::move(now), tr(L"Changed the story text"));
        }
        if (!ok) typed_ = true;  // (the text stays in its field, to be corrected)
        if (!ok) shellErrorBox(trMessage(error), tr(L"Could not change the story text"));
        committing_ = false;
        return ok;
    }
    // A file of the user's for the selected page. False: not a file for it.
    bool addFile(const fs::path& from) {
        std::string ext = modFileLower(narrow(from.extension().wstring()));
        if (ext == ".jpeg") ext = ".jpg";
        const bool video = ext == ".webm", sound = ext == ".wav";
        if (!shown() || !story_.pages() || (!video && !sound && ext != ".png" && ext != ".jpg" && ext != ".dds")) return false;
        if (!gModStory.adding.empty() || !commit()) return true;
        gModStory.adding = video ? tr(L"Adding video\x2026") : sound ? tr(L"Adding sound\x2026") : tr(L"Adding picture\x2026");
        gModStory.adder = std::async(std::launch::async, [this, from, ext, video, sound, folder = of_, texts = texts_, which = which_, page = page_, was = story_.bytes(), data = &shellState().data] {
            std::string value, error;
            bool ok = false;
            try {
                const stardraft::ModFolderFiles files(*data, folder);
                const std::string stem = narrow(from.stem().wstring());
                Bytes b;
                stardraft::GameFilePicture p;
                stardraft::PortraitVideo v;
                if (!modFileReadDisk(from, b, error)) ok = false;
                else if (video) ok = stardraft::decodeWebm(b, v, error, 1, false, 64) && stardraft::storyAddFile(*data, files, stem, ext, b, value, error);
                else if (sound) ok = (modFileSoundReads(b) || (error = "StarDraft cannot read this sound", false)) && stardraft::storyAddFile(*data, files, stem, ext, b, value, error);
                else ok = stardraft::gameFilePicture(*data, "a" + ext, b, 0, 0, p, error) && stardraft::storyAddPicture(*data, files, stem, p.picture, value, error);
            } catch (const std::exception& e) {  // (a damaged file can ask for more memory than there is)
                error = e.what();
            }
            shellPost([this, ok, error, value, video, sound, folder, texts, which, page, was] {
                gModStory.adding.clear();
                if (ok) modCampaignChanged(value);
                if (!ok) shellErrorBox(trMessage(error), tr(L"Could not add the file"));
                else if (of_ == folder && texts_ == texts && which_ == which && page_ == page && story_.bytes() == was) use(sound ? "SOUND" : video ? videoName() : "BACKGROUND", value);
                else setMessage(tr(L"Added ") + widen(value));
                invalidate();
            });
        });
        return invalidate(), true;
    }

    void paint(draw::Canvas& c) override {
        hits_.clear(), tiles_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        follow();
        const stardraft::CampaignMission* m = modCampaignSelected();
        if (!m || stories_.empty()) return hideSide();
        const int right = width(), h = scale(28);
        // Whose text it is, and what applies to all of it.
        const bool mod = stories_[size_t(which_)].mod;
        const std::wstring about = !gModStory.adding.empty() ? gModStory.adding : stories_[size_t(which_)].none ? tr(L"No text") : !mod ? tr(L"Game file") : lang_.empty() || stories_[size_t(which_)].own ? tr(L"Mod file") : tr(L"All languages");
        c.text({0, 0, right, h}, about, mod && gModStory.adding.empty() ? kGood : kDim, draw::kMiddle);
        int bx = right;
        const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) {
            const draw::Rect r{bx - c.measure(text) - scale(24), 0, bx, h};
            kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hits_.push_back({r, [click = std::move(click)](draw::Rect) { click(); }, tip});
            bx = r.left - scale(8);
        };
        if (m->canReset) button(tr(L"Reset text"), [this] { reset(); }, lang_.empty() ? tr(L"Reset to the game text") : tr(L"Use the text for all languages"));
        if (stories_[size_t(which_)].old) button(tr(L"Previous version"), [this] { back(); }, tr(L"Restore the file before the last change"));
        for (int k = 1; stories_.size() > 1 && k >= 0; --k) {
            const std::wstring text = k ? L"SD" : L"HD";
            const draw::Rect r{bx - c.measure(text) - scale(24), 0, bx, h};
            c.text(r, text, kitpaint::drawSegmentFace(c, r, !k, k == 1, which_ == k, r.contains(mouse_)), draw::kMiddle | draw::kCenter);
            hits_.push_back({r, [this, k](draw::Rect) { if (commit()) which_ = k, page_ = 0, reveal_ = true, stop(), show(); }, k ? tr(L"Text for SD graphics") : tr(L"Text for HD graphics")});
            bx = r.left;
        }
        int y = h + scale(8);
        if (!story_.pages()) {
            hideSide();
            const draw::Rect r{0, y, std::min(right, scale(320)), y + h};
            kitpaint::drawAddRowFace(c, r, tr(L"Add page"), r.contains(mouse_));
            hits_.push_back({r, [this](draw::Rect) { change([](Story& s, std::string& e) { return s.add(0, e); }, tr(L"Added a page")); }, L""});
            return;
        }
        modStoryArt(pictureOf(story_, size_t(page_)), isVideo(story_, size_t(page_)), sd(), true);  // (read first)
        y = paintStrip(c, y) + scale(10);
        // The page, and beside it what it has.
        const int room = height() - y, sideMin = std::clamp(right * 2 / 5, scale(250), scale(400)), stageW = std::max(scale(80), std::min(right - sideMin - scale(16), room * 4 / 3));
        stage_ = {0, y, stageW, y + stageW * 3 / 4};
        paintStage(c);
        paintSide(c, {stageW + scale(16), y, right, std::min(height(), std::max(stage_.bottom, y + scale(330)))});
    }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        hoverPlace_ = -1;
        for (size_t k = 0; e.kind != draw::MouseKind::Leave && k < places_.size(); ++k)
            if (places_[k].contains(e.pt)) hoverPlace_ = int(k);
        if (e.kind == draw::MouseKind::Wheel) {
            for (const Hit& h : hits_)
                if (h.step && h.r.contains(e.pt) && draw::wheelStep(e)) {  // (as a drop-down: away from the user, the one before)
                    const auto step = h.step;
                    wheelAcc_ += e.wheel;
                    if (const int by = -int(wheelAcc_)) wheelAcc_ += float(by), steps([&] { step(by); });
                    return invalidate(), true;
                }
            wheelAcc_ = 0;
            if (e.pt.y >= stage_.top) return false;
            return stripAt_ -= int(std::lround(e.wheel * scale(60))), invalidate(), true;
        }
        if (press_ >= 0) {
            if (e.kind == draw::MouseKind::Move && !dragging_ && std::abs(e.pt.x - pressX_) > scale(6)) dragging_ = true;
            if (e.kind == draw::MouseKind::Up) {
                const int from = std::exchange(press_, -1), to = dropAt(e.pt.x);
                const bool moves = std::exchange(dragging_, false);
                if (draw::Host* host_ = host()) host_->capture(*this, false);
                if (moves && to != from && to != from + 1) movePage(from, to > from ? to - 1 : to);
            }
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        const bool down = e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick;
        if (!down || (e.button != 0 && e.button != 1)) return false;
        if (!hasFocus()) focus();  // (a text being typed goes in: onFocusLost)
        if (typed_) return invalidate(), true;
        for (size_t k = 0; k < tiles_.size(); ++k)
            if (tiles_[k].contains(e.pt) && strip_.contains(e.pt)) {
                select(int(k));
                if (e.button == 1) return menu(e.pt), true;
                press_ = int(k), pressX_ = e.pt.x;
                if (draw::Host* host_ = host()) host_->capture(*this, true);
                return invalidate(), true;
            }
        if (e.button != 0 && e.pt.x < stage_.right) return true;  // (the menu of a value opens with both buttons)
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(e.pt)) {
                const auto f = it->click;
                const draw::Rect r = it->r;
                return f(r), invalidate(), true;
            }
        return true;
    }
    draw::Rect wheelTarget(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.step && h.r.contains(pt)) return h.r;
        return {};
    }
    void captureLost() override { press_ = -1, dragging_ = false; }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.key != draw::Key::Left && e.key != draw::Key::Right) || !hasFocus()) return false;
        const int to = page_ + (e.key == draw::Key::Left ? -1 : 1);
        if (to >= 0 && to < int(story_.pages())) select(to);
        return invalidate(), true;
    }
    draw::Cursor cursor(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(pt)) return it->tip;
        return {};
    }
    std::string state() const {
        if (stories_.empty() || !story_.pages()) return {};
        std::string t = "; story " + std::string(stories_.size() > 1 ? which_ ? "SD, " : "HD, " : "") + "page " + std::to_string(page_ + 1) + " of " + std::to_string(story_.pages()) + ":";
        for (int k = 0; k < stardraft::kStoryParts; ++k)
            if (const auto s = story_.setting(size_t(page_), Part(k)); !s.name.empty()) t += " " + s.name + (s.value.empty() ? "" : "=" + s.value) + (s.own ? "" : "*");
        if (!gModStory.video.empty()) t += gModStory.play && gModStory.play->begun ? " (plays)" : " (loads)";
        return t;
    }

private:
    struct Hit {
        draw::Rect r;
        std::function<void(draw::Rect)> click;
        std::wstring tip;
        std::function<void(int)> step = nullptr;  // the wheel: so many values on
    };
    stardraft::kit::Dropdown time_, fade_;
    std::string timeShown_ = "?", fadeShown_ = "?";
    bool stepping_ = false, pending_ = false;  // pending_: story_ has a change of the wheel that is not in the file yet
    int stepNo_ = 0, hoverPlace_ = -1;
    float wheelAcc_ = 0;
    std::vector<draw::Rect> places_;
    stardraft::kit::TextField field_;
    Story story_;
    std::vector<stardraft::CampaignStory> stories_;  // the mission's: for HD, then for SD
    std::string texts_;
    fs::path of_;
    std::string lang_;  // (the stories are for its players)
    int which_ = 0, page_ = 0;
    std::string shown_;  // the text in the field, as the file has it
    bool typed_ = false, committing_ = false, dragging_ = false, videoTick_ = false;
    int press_ = -1, pressX_ = 0, stripAt_ = 0;
    bool reveal_ = true;
    draw::Rect strip_{}, stage_{};
    std::vector<draw::Rect> tiles_;
    std::vector<Hit> hits_;
    draw::Point mouse_{-1, -1};
    draw::Bitmap frame_;
    int frameOf_ = -1;

    // The mission that is selected, as it is now. A text being typed stays, with the files as they were when it began.
    void follow() {
        const stardraft::CampaignMission* m = modCampaignSelected();
        const bool other = !m || texts_ != m->texts || of_ != gModCampaign.folder || lang_ != gModCampaign.language;
        if (other) typed_ = false, page_ = which_ = stripAt_ = 0, reveal_ = true, stop(), modStoryDropJobs();
        if (!m) return stories_.clear(), texts_.clear(), void(story_ = Story());
        if (typed_ || pending_) return;
        texts_ = m->texts, of_ = gModCampaign.folder, lang_ = gModCampaign.language, stories_ = m->stories;
        show(other);
    }
    // The shown file, page and text by stories_, which_ and page_, at once: a click or a key can come before the next paint.
    void show(bool always = false) {
        which_ = std::clamp(which_, 0, std::max(0, int(stories_.size()) - 1));
        const Bytes now = stories_.empty() ? Bytes() : stories_[size_t(which_)].bytes;
        if (story_.bytes() != now || !story_.pages()) story_ = Story(now);
        page_ = std::clamp(page_, 0, std::max(0, int(story_.pages()) - 1));
        if (const std::string text = story_.text(size_t(page_)); always || (shown_ != text && narrow(field_.text()) != text)) showText();
        else shown_ = text;
        if (!gModStory.video.empty() && (!story_.pages() || !isVideo(story_, size_t(page_)) || pictureOf(story_, size_t(page_)) != gModStory.video)) stop();
    }
    // Another program changed the files while `typed` was typed: the files as they are now, and the page that the text is for. False: the text
    // does not go into them.
    bool follows(const std::string& typed) {
        const std::string texts = texts_, name = stories_[size_t(which_)].name;
        const fs::path folder = of_;
        auto now = stardraft::campaignStories(shellState().data, stardraft::ModFolderFiles(shellState().data, of_), texts_, lang_);
        const auto file = std::find_if(now.begin(), now.end(), [&](const auto& s) { return s.name == name; });
        const Story there = file == now.end() ? Story() : Story(file->bytes);
        size_t page = there.find(story_, size_t(page_));
        bool lost = page == Story::npos && there.pages() != story_.pages();
        if (page == Story::npos && !lost) {
            typed_ = true;  // (it stays in its field while the box shows)
            const bool mine = shellAskYesNo(tr(L"Another program changed this page. Replace its text with yours?"), tr(L"Story text"), tr(L"Replace"), tr(L"Keep"));
            lost = mine && (texts_ != texts || of_ != folder || !typed_);
            if (mine) page = size_t(page_);
            typed_ = false;
        }
        if (texts_ == texts && of_ == folder) {
            const bool found = file != now.end();
            if (found) which_ = int(file - now.begin());
            if (page != Story::npos) page_ = int(page), reveal_ = true;
            if (now.empty()) stories_.clear(), show(true), modCampaignChanged(texts_);
            else take(std::move(now), tr(L"Another program changed the story text"), page == Story::npos || lost);
        }
        if (!lost) return page != Story::npos;
        if (host()) host()->setClipboardText(typed);
        shellErrorBox(tr(L"Another program changed the pages. Your text is in the clipboard."), tr(L"Could not change the story text"));
        return false;
    }
    void showText() { shown_ = story_.text(size_t(page_)), field_.setText(widen(shown_)); }
    std::string videoName() const { return isVideo(story_, size_t(page_)) ? story_.setting(size_t(page_), Part::Picture).name : "VIDEO"; }
    // The files as they are after a change that is not of one page.
    void reread(const std::wstring& done) {
        auto now = stardraft::campaignStories(shellState().data, stardraft::ModFolderFiles(shellState().data, of_), texts_, lang_);
        which_ = std::clamp(which_, 0, std::max(0, int(now.size()) - 1)), stop();
        if (!now.empty()) return take(std::move(now), done);
        stories_.clear(), show(true), modCampaignChanged(texts_), setMessage(done);
    }
    void select(int page) {
        if (page == page_ || !commit()) return;
        page_ = page, reveal_ = true, stop(), show();
    }
    // `stories`: the files after a change that was made here.
    void take(std::vector<stardraft::CampaignStory> stories, const std::wstring& done, bool always = false) {
        for (auto& m : gModCampaign.missions) {
            if (m.texts != texts_) continue;
            m.stories = stories, m.pages = stardraft::storyPages(stories[0].bytes), m.modTexts = false;
            for (const auto& s : stories) m.modTexts |= s.mod;
        }
        stories_ = std::move(stories), show(always);
        modCampaignChanged(texts_), setMessage(done);
    }
    bool change(const std::function<bool(Story&, std::string&)>& f, const std::wstring& done, int page = -1) {
        if (stories_.empty() || (stepping_ ? typed_ && !commit() : !commit())) return false;
        Story s = story_;
        std::string error;
        if (stepping_ && host()) {
            if (!f(s, error)) return shellErrorBox(trMessage(error), tr(L"Could not change the story text")), false;
            story_ = std::move(s), pending_ = true;
            host()->timer(600, [this, n = ++stepNo_] { if (n == stepNo_) flush(); });
            return invalidate(), true;
        }
        std::vector<stardraft::CampaignStory> now = stories_;
        const bool ok = f(s, error) && (s.bytes() == story_.bytes() || stardraft::campaignSetStory(stardraft::ModFolderFiles(shellState().data, of_), now[size_t(which_)], s.bytes(), error));
        if (!ok) return modCampaignChanged(texts_), shellErrorBox(trMessage(error), tr(L"Could not change the story text")), false;
        if (s.bytes() == story_.bytes()) return true;
        if (page >= 0) page_ = page, reveal_ = true, stop();
        return take(std::move(now), done), true;
    }
    // The wheel and the arrow keys: the page shows each value at once, and the file gets the last one, as one change.
    void steps(const std::function<void()>& f) { stepping_ = true, f(), stepping_ = false; }
    bool flush() {
        if (!std::exchange(pending_, false)) return true;
        std::vector<stardraft::CampaignStory> now = stories_;
        std::string error;
        if (story_.bytes() == now[size_t(which_)].bytes) return true;
        if (stardraft::campaignSetStory(stardraft::ModFolderFiles(shellState().data, of_), now[size_t(which_)], story_.bytes(), error)) return take(std::move(now), tr(L"Changed the page")), true;
        if (typed_) {  // (the value is lost, but not the text that is being typed)
            std::string text = narrow(field_.text());
            std::erase(text, '\r');
            const bool was = std::exchange(committing_, true);
            story_ = Story(stories_[size_t(which_)].bytes), typed_ = false;
            if (follows(text)) field_.setText(widen(text)), typed_ = true;
            committing_ = was, setMessage(tr(L"Could not change the story text"));
        } else {
            reread(tr(L"Could not change the story text"));
        }
        return shellErrorBox(trMessage(error), tr(L"Could not change the story text")), false;
    }
    void pickNumber(Part part, int n) {
        set(part, part == Part::Time ? "DISPLAYTIME" : "FADESPEED", std::to_string(n));
        (part == Part::Time ? timeShown_ : fadeShown_) = "?";  // (the control shows what the page has, also after a refusal)
        invalidate();
    }
    static stardraft::kit::DropdownItem numbered(const std::wstring& label, int n) {
        stardraft::kit::DropdownItem i{label, -1, n};
        i.numberHidden = true;
        return i;
    }
    static stardraft::kit::DropdownItem timeItem(int ms) { return numbered(widen(modStorySeconds(std::to_string(ms))) + tr(L" s"), ms); }
    static stardraft::kit::DropdownItem fadeItem(int n) { return numbered(std::to_wstring(n) + (n == 100 ? tr(L" (default)") : std::wstring()), n); }
    // The values of the game's own pages (it has one fade speed), and the page's.
    void showNumber(stardraft::kit::Dropdown& d, std::string& shown, const stardraft::StorySetting& s, draw::Rect r) {
        d.setVisible(true), d.setFrame({r.left, r.top - scale(1), std::min(r.right, r.left + scale(132)), r.bottom + scale(1)});
        const bool time = &d == &time_;
        d.setDim(!s.own), d.setTip(!s.own && !s.name.empty() ? tr(L"Same as the page before") : time ? tr(L"Time on the screen, in seconds") : std::wstring());
        const std::string now = s.name.empty() ? "" : s.value;
        if (shown == now) return;
        shown = now;
        std::vector<int> all = time ? std::vector<int>{0, 5000, 6000, 8000, 10000, 15000, 20000, 25000, 30000, 35000, 45000} : std::vector<int>{0, 50, 100, 200, 500, 1000};
        const bool number = !now.empty() && now.size() < 9 && now.find_first_not_of("0123456789") == std::string::npos;
        const int n = number ? std::stoi(now) : -1;
        if (n >= 0 && std::find(all.begin(), all.end(), n) == all.end()) all.push_back(n), std::sort(all.begin(), all.end());
        std::vector<stardraft::kit::DropdownItem> items;
        for (const int v : all) items.push_back(time ? timeItem(v) : fadeItem(v));
        d.setItems(std::move(items)), d.setPlaceholder(now.empty() ? tr(L"None") : widen(now));
        d.setValue(n < 0 ? -1 : int(std::find(all.begin(), all.end(), n) - all.begin()));
    }
    void hideSide() {
        for (draw::View* v : std::initializer_list<draw::View*>{&field_, &time_, &fade_}) v->setVisible(false);
        places_.clear(), hoverPlace_ = -1;
    }
    // The value `by` after the one now in `all` (not past the ends).
    static std::string beside(const std::vector<std::string>& all, const std::string& now, int by) {
        int at = 0;
        for (size_t k = 0; k < all.size(); ++k)
            if (modFileLower(all[k]) == modFileLower(now)) at = int(k);
        return all.empty() ? now : all[size_t(std::clamp(at + by, 0, int(all.size()) - 1))];
    }
    static std::vector<std::string> inOrder(const std::vector<stardraft::StoryChoices::Item>& files) {  // (as the lists have them)
        std::vector<std::string> out;
        for (const bool mod : {true, false})
            for (const auto& f : files)
                if (f.mod == mod) out.push_back(f.value);
        return out;
    }
    std::vector<ModTilePick::Tile> fontTiles() const {
        // (many of the game's have the same color: one of each)
        const std::string now = story_.setting(size_t(page_), Part::Font).value;
        std::vector<ModTilePick::Tile> tiles;
        std::set<uint32_t> seen;
        for (const auto& f : gModCampaign.choices.fonts) {
            ModTilePick::Tile t;
            t.value = f.value, t.color = int(modStoryFont(f.value)), t.mod = f.mod;
            if (seen.insert(uint32_t(t.color)).second) tiles.push_back(std::move(t));
        }
        const std::string mine = now.empty() ? Story::kFont : now;
        for (auto& t : tiles)
            if (t.color == int(modStoryFont(mine))) return t.value = mine, tiles;
        ModTilePick::Tile t;
        t.value = mine, t.color = int(modStoryFont(mine));
        return tiles.insert(tiles.begin(), std::move(t)), tiles;
    }
    bool set(Part part, const std::string& name, const std::string& value) {
        return change([&, page = size_t(page_)](Story& s, std::string& e) { return s.set(page, part, name, value, e); }, tr(L"Changed the page"));
    }
    // A picture, a video or a sound on the page. Between a picture and a video, the time and the place of the text are those of the game's own pages.
    void use(const std::string& name, const std::string& value) {
        stop();
        change([&, page = size_t(page_)](Story& s, std::string& e) {
            if (name == "SOUND") return value.empty() ? s.clearSound(page, e) : s.set(page, Part::Sound, name, value, e);
            const bool video = name != "BACKGROUND", before = isVideo(s, page), first = s.setting(page, Part::Picture).name.empty();
            const std::string place = s.setting(page, Part::Place).name;
            if (!s.set(page, Part::Picture, name, value, e)) return false;
            if (video == before && !first) return true;
            if (!s.set(page, Part::Time, "DISPLAYTIME", video ? "0" : "5000", e)) return false;
            return video ? s.set(page, Part::Place, "TEXTBOX", "", e) : (place != "TEXTBOX" && !place.empty()) || s.set(page, Part::Place, "SCREENLOWERLEFT", "", e);
        }, tr(L"Changed the page"));
    }
    static bool isVideo(const Story& s, size_t page) { return s.setting(page, Part::Picture).name.starts_with("VIDEO"); }
    static std::string pictureOf(const Story& s, size_t page) {
        const std::string v = s.setting(page, Part::Picture).value;
        return v.empty() ? Story::kBlack : v;
    }
    bool sd() const { return which_ == 1; }
    void movePage(int from, int to) {
        change([from, to](Story& s, std::string& e) { return s.move(size_t(from), size_t(to), e); }, tr(L"Moved the page"), to);
    }
    void duplicate() { change([page = size_t(page_)](Story& s, std::string& e) { return s.duplicate(page, e); }, tr(L"Duplicated the page"), page_ + 1); }
    void remove() { change([page = size_t(page_)](Story& s, std::string& e) { return s.remove(page, e); }, tr(L"Deleted the page"), std::max(0, std::min(page_, int(story_.pages()) - 2))); }
    void reset() {
        if (!commit()) return;
        std::string error;
        const bool ok = stardraft::campaignResetTexts(stardraft::ModFolderFiles(shellState().data, of_), texts_, error, lang_);
        reread(ok ? tr(L"Reset the story text") : tr(L"Could not reset the story text"));
        if (!ok) shellErrorBox(trMessage(error), tr(L"Could not reset the story text"));
    }
    void back() {
        if (!commit()) return;
        std::string error;
        const bool ok = stardraft::campaignStoryBack(stardraft::ModFolderFiles(shellState().data, of_), stories_[size_t(which_)], error);
        reread(ok ? tr(L"Restored the previous version") : tr(L"Could not change the story text"));
        if (!ok) shellErrorBox(trMessage(error), tr(L"Could not change the story text"));
    }
    draw::Point below(draw::Rect r) const {
        const draw::Point o = origin();
        return {o.x + r.left, o.y + r.bottom + scale(2)};
    }

    // --- The pages beside each other ---
    int paintStrip(draw::Canvas& c, int y) {
        const int n = int(story_.pages()), th = scale(60), tw = th * 4 / 3, gap = scale(8), iconW = scale(28), icons = 3 * iconW + scale(16);
        const int all = n * (tw + gap), room = width() - icons;
        if (std::exchange(reveal_, false)) stripAt_ = std::clamp(stripAt_, (page_ + 1) * (tw + gap) - room, page_ * (tw + gap));
        stripAt_ = std::clamp(stripAt_, 0, std::max(0, all - room));
        strip_ = {0, y, room, y + th};
        c.pushClip(strip_);
        for (int k = 0; k < n; ++k) {
            const draw::Rect r{k * (tw + gap) - stripAt_, y, k * (tw + gap) - stripAt_ + tw, y + th};
            tiles_.push_back(r);
            paintThumb(c, r, size_t(k));
            if (k == page_) c.frame(r, kAccent, scale(2));
            else c.frame(r, r.contains(mouse_) ? kText : kBorder);
        }
        if (dragging_) {
            const int x = std::clamp(dropAt(mouse_.x) * (tw + gap) - stripAt_ - gap / 2, scale(1), room - scale(1));
            c.fill({x - scale(1), y, x + scale(1), y + th}, kAccent);
        }
        c.popClip();
        int x = std::min(all - stripAt_, room) + scale(4);
        const auto icon = [&](UiIcon i, kitpaint::Tone tone, std::function<void()> click, const std::wstring& tip) {
            const draw::Rect r{x, y + (th - iconW) / 2, x + iconW, y + (th + iconW) / 2};
            kitpaint::drawIconFace(c, r, i, tone, false, r.contains(mouse_));
            hits_.push_back({r, [click = std::move(click)](draw::Rect) { click(); }, tip});
            x = r.right + scale(4);
        };
        icon(UiIcon::Add, kitpaint::Tone::Normal, [this] { change([page = size_t(page_)](Story& s, std::string& e) { return s.add(page, e); }, tr(L"Added a page"), page_ + 1); }, tr(L"Add page"));
        icon(UiIcon::Duplicate, kitpaint::Tone::Normal, [this] { duplicate(); }, tr(L"Duplicate page"));
        if (n > 1) icon(UiIcon::Delete, kitpaint::Tone::Danger, [this] { remove(); }, tr(L"Delete page"));
        return y + th;
    }
    void paintThumb(draw::Canvas& c, draw::Rect r, size_t page) {
        c.fill(r, draw::rgb(0, 0, 0));
        const bool video = isVideo(story_, page);
        ModStoryArt& a = modStoryArt(pictureOf(story_, page), video, sd(), false);
        if (a.thumb.width()) c.bitmap(a.thumb, {0, 0, a.thumb.width(), a.thumb.height()}, r, true);
        const std::string text = int(page) == page_ && typed_ ? narrow(field_.text()) : story_.text(page);
        paintText(c, r, page, widen(text));
        if (video) c.icon({r.right - scale(20), r.top, r.right, r.top + scale(20)}, int(UiIcon::Play), kText, scale(12));
    }
    int dropAt(int x) const {
        int to = 0;
        for (const draw::Rect& r : tiles_) to += x > (r.left + r.right) / 2;
        return to;
    }
    void menu(draw::Point at) {
        MenuModel m;
        const auto item = [&m](int id, const wchar_t* label, bool enabled = true) {
            MenuItem it;
            it.id = id, it.label = label, it.grayed = !enabled;
            m.push_back(std::move(it));
        };
        const int n = int(story_.pages());
        item(5, L"Cut", n > 1), item(6, L"Copy"), item(7, L"Paste"), item(1, L"Duplicate"), item(2, L"Move left", page_ > 0), item(3, L"Move right", page_ + 1 < n), item(4, L"Delete", n > 1);
        modFilesMenu(*this, at, m, [this](int pick) {
            if (pick == 1) duplicate();
            if (pick == 2) movePage(page_, page_ - 1);
            if (pick == 3) movePage(page_, page_ + 1);
            if (pick == 4) remove();
            if (pick >= 5) focus(), command(pick == 5 ? ID_EDIT_CUT : pick == 6 ? ID_EDIT_COPY : ID_EDIT_PASTE);
            invalidate();
        });
    }

    // --- The page as the game shows it ---
    // The text at its place, 640 x 480 to a screen. Returns where it is.
    draw::Rect paintText(draw::Canvas& c, draw::Rect r, size_t page, const std::wstring& text, const std::string& at = {}) {
        const std::string place = at.empty() ? story_.setting(page, Part::Place).name : at;
        const auto it = gModCampaign.places.find(place.empty() ? "SCREENLEFT" : place);
        const stardraft::UiRect p = it == gModCampaign.places.end() ? stardraft::UiRect{60, 0, 520, 480} : it->second;
        const double k = double(r.width()) / 640;
        const draw::Rect box{r.left + int(p.x * k), r.top + int(p.y * k), r.left + int((p.x + p.w) * k), r.top + int((p.y + p.h) * k)};
        if (!at.empty()) c.frame(box, kAccent);
        if (text.empty()) return {};
        draw::FontDesc fd;
        fd.px = std::max(2, int(std::lround(15 * k))), fd.zoomed = true;
        const draw::Font was = c.setFont(c.font(fd));
        const draw::Color color = modStoryRgb(modStoryFont(story_.setting(page, Part::Font).value));
        c.pushClip(r);
        int y = box.top, wide = 0;
        for (size_t from = 0; from <= text.size() && y < r.bottom;) {
            const size_t e = std::min(text.find(L'\n', from), text.size());
            const std::wstring line = text.substr(from, e - from);
            const int h = line.empty() ? c.metrics().height : c.measureBox(line, box.width(), draw::kWrap).y;
            wide = std::max(wide, line.empty() ? 0 : c.measureBox(line, box.width(), draw::kWrap).x);
            const int off = std::max(1, int(std::lround(k)));
            if (k > 0.4) c.text({box.left + off, y + off, box.right + off, y + h + off}, line, draw::rgb(0, 0, 0), draw::kWrap);
            c.text({box.left, y, box.right, y + h}, line, color, draw::kWrap);
            y += h, from = e + 1;
        }
        c.popClip();
        c.setFont(was);
        return {box.left, box.top, std::min(box.left + wide, r.right), std::min(y, r.bottom)};
    }
    void paintStage(draw::Canvas& c) {
        const size_t page = size_t(page_);
        const bool video = isVideo(story_, page);
        const std::string value = pictureOf(story_, page);
        ModStoryArt& a = modStoryArt(value, video, sd(), true);
        modStoryDropLarge(value, sd());
        c.fill(stage_, draw::rgb(0, 0, 0));
        draw::Bitmap& b = a.large.width() ? a.large : a.thumb;
        if (!(gModStory.play && paintFrame(c)) && b.width()) c.bitmap(b, {0, 0, b.width(), b.height()}, stage_, true);
        const bool plays = !gModStory.video.empty();  // (after the frame: the last one ends it)
        if (a.missing) c.text(stage_, tr(L"No picture"), kDim, draw::kMiddle | draw::kCenter);
        const draw::Rect words = paintText(c, stage_, page, typed_ ? field_.text() : widen(story_.text(page)), hoverPlace_ >= 0 ? modStoryPlaces()[size_t(hoverPlace_)].first : "");
        const bool over = stage_.contains(mouse_);
        c.frame(stage_, over && !video ? kAccent : kBorder);
        const auto edit = [&] {
            if (words.width() > 0) hits_.push_back({words, [this](draw::Rect) { field_.focus(); }, tr(L"Edit text")});
        };
        if (!video) {
            hits_.push_back({stage_, [this](draw::Rect) { pickPicture({mouse_.x, mouse_.y, mouse_.x, mouse_.y}); }, tr(L"Change picture")});
            return edit();
        }
        const auto play = [this, value](draw::Rect) { playVideo(value); };
        hits_.push_back({stage_, play, plays ? tr(L"Stop") : tr(L"Play")});
        edit();
        const draw::Rect r{stage_.left + scale(8), stage_.bottom - scale(44), stage_.left + scale(44), stage_.bottom - scale(8)};
        kitpaint::drawIconFace(c, r, plays ? UiIcon::Stop : UiIcon::Play, kitpaint::Tone::Normal, plays, over);
    }
    void stop() {
        if (gModStory.play) gModStory.play->stop();
        gModStory.video.clear(), gModStory.play.reset(), frame_ = draw::Bitmap(), frameOf_ = -1;
    }
    // Another page or tab shows: the video stops.
    void watch(const std::string& key) {
        if (!host()) return stop();
        host()->timer(1000, [this, key] {
            if (gModStory.video.empty() || gModStory.videoOf != key) return;
            if (!shown()) return stop();
            watch(key);
        });
    }
    void playVideo(const std::string& value) {
        if (!gModStory.video.empty()) return stop();
        gModStory.video = value, gModStory.videoOf = (sd() ? "SD " : "HD ") + narrow(of_.wstring()) + "|" + value;
        if (!gModStory.decoding) decode();  // (else after the one that is being read)
        watch(gModStory.videoOf);
    }
    void decode() {
        const std::string value = gModStory.video;
        const auto play = gModStory.play = std::make_shared<ModStoryVideo>();
        gModStory.decoding = true;
        gModStory.player = std::async(std::launch::async, [this, value, play, folder = of_, language = lang_, sd = sd(), data = &shellState().data] {
            stardraft::PortraitVideo v;
            std::string error;
            bool some = false;
            try {
                const stardraft::ModFolderFiles files(*data, folder);
                stardraft::StoryFile f;
                Bytes b;
                if (!stardraft::storyFile(*data, files, value, sd, f, language)) error = "The file is not there";
                else if (modStoryRead(*data, files, f, b, error)) {
                    stardraft::decodeWebm(b, v, error, SIZE_MAX, false, 960, [&](std::vector<uint8_t> picture) {
                        std::unique_lock g(play->lock);
                        play->room.wait(g, [&] { return play->stopped || play->pictures.size() < ModStoryVideo::kAhead; });
                        if (play->stopped) return false;
                        play->width = v.width, play->height = v.height, play->fps = v.fileFps >= 1 && v.fileFps <= 120 ? v.fileFps : v.fps;
                        play->pictures.push_back(std::move(picture));
                        if (!std::exchange(some, true)) shellPost([] { modStoryRepaint(); });
                        return true;
                    });
                }
            } catch (const std::exception& e) {
                error = e.what();
            }
            {
                std::lock_guard g(play->lock);
                play->end = true;
            }
            shellPost([this, play, some, error] {
                gModStory.decoding = false;
                if (gModStory.video.empty()) return;
                if (gModStory.play != play) return decode();  // (another one, or the same one again)
                if (!some) stop(), setMessage(tr(L"Could not play the video. ") + trMessage(error));
                modStoryRepaint();
            });
        });
    }
    // False: there is no picture yet, or the video has ended.
    bool paintFrame(draw::Canvas& c) {
        const auto play = gModStory.play;
        ModStoryVideo& v = *play;
        std::unique_lock g(v.lock);
        if (v.pictures.empty()) return false;
        const auto now = std::chrono::steady_clock::now();
        if (!v.begun) v.begun = true, v.started = now;
        const size_t at = size_t(std::max(0.0, std::chrono::duration<double>(now - v.started).count() * v.fps));
        while (v.pictures.size() > 1 && v.first < at) v.pictures.pop_front(), ++v.first;
        v.room.notify_all();
        if (v.end && v.pictures.size() == 1 && at > v.first) return g.unlock(), stop(), false;
        if (frameOf_ != int(v.first)) {
            frameOf_ = int(v.first);
            if (frame_.width() != v.width || frame_.height() != v.height) frame_.resize(v.width, v.height), frame_.opaque = true;
            std::memcpy(frame_.pixels(), v.pictures.front().data(), v.pictures.front().size());
            frame_.changed();
        }
        const double fps = v.fps, k = std::min(double(stage_.width()) / v.width, double(stage_.height()) / v.height);
        const int w = int(v.width * k), h = int(v.height * k), x = stage_.left + (stage_.width() - w) / 2, y = stage_.top + (stage_.height() - h) / 2;
        c.bitmap(frame_, {0, 0, v.width, v.height}, {x, y, x + w, y + h}, true);
        if (!videoTick_ && host()) videoTick_ = true, host()->timer(std::max(15, int(1000 / fps)), [this] { videoTick_ = false, invalidate(); });
        return true;
    }

    // --- What the page has ---
    void paintSide(draw::Canvas& c, draw::Rect a) {
        const size_t page = size_t(page_);
        const bool video = isVideo(story_, page);
        const int rowH = std::clamp((a.height() - scale(96)) / (video ? 6 : 5), scale(24), scale(30)), labelW = scale(104), cols = a.width() >= scale(500) ? 2 : 1, colW = (a.width() - (cols - 1) * scale(16)) / cols;
        int y = a.top, col = 0;
        const auto chip = [&](draw::Rect r, const std::wstring& text, bool own, std::function<void(draw::Rect)> click, const std::wstring& tip, std::function<void(int)> step, int color = -1) {
            r.right = std::min(r.right, r.left + (color >= 0 ? scale(64) : std::max(scale(132), c.measure(text) + scale(32))));
            if (r.right <= r.left) return r;
            kitpaint::drawChoiceFace(c, r, text, own ? kText : kDim, r.contains(mouse_));
            if (color >= 0) kitpaint::drawBox(c, {r.left + scale(6), r.top + scale(5), r.right - scale(24), r.bottom - scale(5)}, modStoryRgb(uint32_t(color)), kBorder);
            hits_.push_back({r, std::move(click), own ? tip : tr(L"Same as the page before"), std::move(step)});
            return r;
        };
        const auto row = [&](const std::wstring& label) {
            const int x = a.left + col * (colW + scale(16));
            c.text({x, y, x + labelW, y + rowH}, label, kDim, draw::kMiddle | draw::kEllipsis);
            const draw::Rect r{x + labelW, y + scale(3), x + colW, y + rowH - scale(3)};
            if (++col == cols) col = 0, y += rowH;
            return r;
        };
        // A picture or a video, and which one.
        int x = a.left;
        for (int k = 0; k < 2; ++k) {
            const std::wstring text = k ? tr(L"Video") : tr(L"Picture");
            const draw::Rect r{x, y, x + c.measure(text) + scale(20), y + scale(28)};
            c.text(r, text, kitpaint::drawSegmentFace(c, r, !k, k == 1, video == (k == 1), r.contains(mouse_)), draw::kMiddle | draw::kCenter);
            hits_.push_back({r, [this, k](draw::Rect at) { k ? pickVideo(at) : pickPicture(at); }, L""});
            x = r.right;
        }
        const auto picture = story_.setting(page, Part::Picture);
        chip({x + scale(8), y + scale(2), a.right, y + scale(26)}, video ? modStoryStem(picture.value) : modStoryPictureName(pictureOf(story_, page)), picture.own || picture.name.empty(), [this, video](draw::Rect r) { video ? pickVideo(r) : pickPicture(r); }, widen(picture.value), [this, video](int by) {
            const std::string now = pictureOf(story_, size_t(page_)), next = beside(inOrder(video ? gModCampaign.choices.videos : gModCampaign.choices.pictures), now, by);
            if (modFileLower(next) != modFileLower(now)) use(video ? videoName() : "BACKGROUND", next);
        });
        y += scale(34);
        if (video) {
            const bool goes = picture.name == "VIDEOAUTOPROCEED";
            const draw::Rect ends = row(tr(L"Video end"));
            int left = ends.left;
            for (int k = 0; k < 2; ++k) {
                const std::wstring text = k ? tr(L"Next page") : tr(L"Wait");
                const draw::Rect one{left, ends.top, std::min(ends.right, left + c.measure(text) + scale(20)), ends.bottom};
                c.text(one, text, kitpaint::drawSegmentFace(c, one, !k, k == 1, picture.own && goes == (k == 1), one.contains(mouse_)), draw::kMiddle | draw::kCenter);
                hits_.push_back({one, [this, k, value = picture.value](draw::Rect) { set(Part::Picture, k ? "VIDEOAUTOPROCEED" : "VIDEO", value); }, picture.own ? tr(L"What the game does after the video") : tr(L"Same as the page before"),
                                 [this](int by) { set(Part::Picture, by > 0 ? "VIDEOAUTOPROCEED" : "VIDEO", story_.setting(size_t(page_), Part::Picture).value); }});
                left = one.right;
            }
        }
        const auto sound = story_.setting(page, Part::Sound);
        draw::Rect r = row(tr(L"Sound"));
        if (!sound.name.empty()) {
            const bool plays = modSoundPlays("mod:" + sound.value);
            const draw::Rect b = kitpaint::square({r.left, r.top, r.left + r.height(), r.bottom});
            kitpaint::drawIconFace(c, b, plays ? UiIcon::Stop : UiIcon::Play, kitpaint::Tone::Normal, plays, b.contains(mouse_));
            hits_.push_back({b, [this, value = sound.value](draw::Rect) { playSound(value); }, plays ? tr(L"Stop") : tr(L"Play")});
            r.left = b.right + scale(4);
        }
        chip(r, sound.name.empty() ? tr(L"None") : modStoryStem(sound.value), true, [this](draw::Rect at) { pickSound(at); }, widen(sound.value), [this](int by) {
            std::vector<std::string> all = inOrder(gModCampaign.choices.sounds);
            all.insert(all.begin(), "");
            const std::string now = story_.setting(size_t(page_), Part::Sound).value, next = beside(all, now, by);
            if (modFileLower(next) != modFileLower(now)) use("SOUND", next);
        });
        const auto time = story_.setting(page, Part::Time), fade = story_.setting(page, Part::Fade), place = story_.setting(page, Part::Place), font = story_.setting(page, Part::Font);
        showNumber(time_, timeShown_, time, row(tr(L"Time")));
        showNumber(fade_, fadeShown_, fade, row(tr(L"Fade speed")));
        paintPlaces(c, row(tr(L"Text position")), place);
        const uint32_t rgb = modStoryFont(font.value);
        chip(row(tr(L"Font color")), L"", font.own || font.name.empty(), [this](draw::Rect at) { pickFont(at); }, L"", [this](int by) {
            std::vector<std::string> all;
            for (const auto& t : fontTiles()) all.push_back(t.value);
            const std::string was = story_.setting(size_t(page_), Part::Font).value, now = was.empty() ? Story::kFont : was, next = beside(all, now, by);
            if (next != now) set(Part::Font, "FONTCOLOR", next);
        }, int(rgb));
        if (col) col = 0, y += rowH;
        for (const std::string& o : story_.others(page)) c.text({a.left, y, a.right, y + scale(24)}, widen(o), kFaint, draw::kMiddle | draw::kEllipsis), y += scale(24);
        y += scale(6);
        field_.setVisible(true);
        field_.setFrame({a.left, std::min(y, a.bottom - scale(56)), a.right, std::max(a.bottom, a.top + scale(56))});
    }
    // The places of the text, each a small screen. The one under the mouse shows on the page.
    void paintPlaces(draw::Canvas& c, draw::Rect r, const stardraft::StorySetting& now) {
        static constexpr std::pair<int, int> kAt[] = {{30, 45}, {70, 45}, {50, 15}, {50, 70}, {50, 45}, {30, 70}, {50, 85}};  // (the middle of the lines, in hundredths)
        const auto& all = modStoryPlaces();
        const int n = int(all.size()), gap = scale(3), w = std::min(scale(30), (r.width() - (n - 1) * gap) / n), h = std::min(r.height(), w * 3 / 4);
        const auto step = [this](int by) {
            std::vector<std::string> names;
            for (const auto& [name, label] : modStoryPlaces()) names.push_back(name);
            const std::string was = story_.setting(size_t(page_), Part::Place).name, next = beside(names, was, by);
            if (next != was) set(Part::Place, next, "");
        };
        places_.clear();
        hits_.push_back({{r.left, r.top, r.left + n * (w + gap) - gap, r.bottom}, [](draw::Rect) {}, L"", step});
        for (int k = 0; k < n; ++k) {
            const draw::Rect p{r.left + k * (w + gap), (r.top + r.bottom - h) / 2, r.left + k * (w + gap) + w, (r.top + r.bottom - h) / 2 + h};
            const bool on = now.name == all[size_t(k)].first, hot = p.contains(mouse_);
            kitpaint::drawBox(c, p, kCtl, on ? (now.own ? kAccent : kDim) : hot ? kBorderHot : kBorder);
            const int lineW = w * (k == 6 ? 7 : 4) / 10, x = p.left + w * kAt[k].first / 100, y = p.top + h * kAt[k].second / 100, thick = std::max(1, scale(1));
            for (int l = k == 6 ? 0 : -1; l < 2; l += 2) {
                const int top = k == 6 ? y - thick : y + l * scale(2);
                c.fill({x - lineW / 2, top, x + lineW / 2, top + thick}, on ? (now.own ? kAccent : kText) : hot ? kText : kDim);
            }
            places_.push_back(p);
            hits_.push_back({p, [this, name = std::string(all[size_t(k)].first)](draw::Rect) { set(Part::Place, name, ""); }, tr(all[size_t(k)].second)});
        }
    }
    // `run` lets the user pick; true: the page is still the same one of the same mod, and its file did not change.
    bool still(const std::function<bool()>& run) {
        const Bytes before = story_.bytes();
        const std::string texts = texts_;
        const fs::path folder = of_;
        const int page = page_, which = which_;
        return run() && of_ == folder && gModCampaign.folder == folder && texts == texts_ && which == which_ && page == page_ && story_.bytes() == before;
    }
    void browse(const std::wstring& title, const std::wstring& name, const std::wstring& patterns) {
        ShellFilePick d;
        d.title = title, d.filters = {{name, patterns}};
        fs::path from;
        if (!still([&] { return from = shellPickFile(d), !from.empty(); })) return;
        if (!addFile(from)) setMessage(tr(L"This file is not for a page"));
    }
    void pickPicture(draw::Rect at) {
        std::vector<ModTilePick::Tile> tiles;
        ModTilePick::Tile own;
        own.browse = true, own.label = tr(L"Browse\x2026");
        tiles.push_back(own);
        for (const bool mod : {true, false})
            for (const auto& p : gModCampaign.choices.pictures) {
                if (p.mod != mod) continue;
                ModTilePick::Tile t;
                t.value = p.value, t.label = modStoryPictureName(p.value), t.mod = p.mod;
                tiles.push_back(std::move(t));
            }
        auto v = std::make_unique<ModTilePick>(std::move(tiles), pictureOf(story_, size_t(page_)), sd());
        const ModTilePick::Tile* got = nullptr;
        if (!still([&] { return (got = modTilePickRun(v, below(at))) != nullptr; })) return;
        if (got->browse) browse(shellTr(L"Select picture"), shellTr(L"Pictures (*.png;*.jpg;*.dds)"), L"*.png;*.jpg;*.jpeg;*.dds");
        else use("BACKGROUND", got->value);
    }
    void pickFont(draw::Rect at) {
        const std::string now = story_.setting(size_t(page_), Part::Font).value;
        auto v = std::make_unique<ModTilePick>(fontTiles(), now.empty() ? Story::kFont : now, sd());
        const ModTilePick::Tile* got = nullptr;
        if (still([&] { return (got = modTilePickRun(v, below(at))) != nullptr; })) set(Part::Font, "FONTCOLOR", got->value);
    }
    std::string pickFile(draw::Rect at, const std::wstring& prompt, const std::vector<stardraft::StoryChoices::Item>& files, const std::string& now, bool none) {
        std::vector<ListPickItem> items;
        const auto put = [&](const std::string& value, const std::wstring& label, const std::wstring& section) {
            ListPickItem i;
            i.value = value, i.label = label, i.section = section;
            items.push_back(std::move(i));
        };
        if (none) put("-", tr(L"None"), L"");
        put("?", tr(L"Browse\x2026"), L"");
        std::string current = now.empty() ? "-" : now;
        for (const bool mod : {true, false})
            for (const auto& f : files) {
                if (f.mod != mod) continue;
                put(f.value, modStoryStem(f.value), mod ? tr(L"Mod files") : tr(L"Game files"));
                if (modFileLower(f.value) == modFileLower(now)) current = f.value;
            }
        ListPickView list(prompt, std::move(items), current);
        return still([&] { return runListPick(list, below(at)); }) ? list.result() : std::string();
    }
    void pickVideo(draw::Rect at) {
        const auto now = story_.setting(size_t(page_), Part::Picture);
        const bool video = isVideo(story_, size_t(page_));
        const std::string got = pickFile(at, tr(L"Search videos"), gModCampaign.choices.videos, video ? now.value : "", false);
        if (got == "?") browse(shellTr(L"Select video"), shellTr(L"Videos (*.webm)"), L"*.webm");
        else if (!got.empty()) use(videoName(), got);
    }
    void pickSound(draw::Rect at) {
        const std::string got = pickFile(at, tr(L"Search sounds"), gModCampaign.choices.sounds, story_.setting(size_t(page_), Part::Sound).value, true);
        if (got == "?") browse(shellTr(L"Select sound"), shellTr(L"Sounds (*.wav)"), L"*.wav");
        else if (!got.empty()) use("SOUND", got == "-" ? "" : got);
    }
    void playSound(const std::string& value) {
        const GameData& data = shellState().data;
        const stardraft::ModFolderFiles files(data, of_);
        stardraft::StoryFile f;
        Bytes b;
        std::string error = "The file is not there";
        if (!stardraft::storyFile(data, files, value, sd(), f, lang_) || !modStoryRead(data, files, f, b, error)) return setMessage(tr(L"Could not play the sound. ") + trMessage(error));
        modSoundPlay("mod:" + value, b);
    }
};
bool modStoryTakes(int id) { return gModStoryView && gModStoryView->takes(id); }
