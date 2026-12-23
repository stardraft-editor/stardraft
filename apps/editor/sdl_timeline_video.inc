// The timeline's Export video: the map's playback from its start to its end in an MP4 file, as the strip plays it (its
// speed, Follow edits, Immersive mode with its sounds), drawn with the map's own renderer at a clock of its own, so the
// video is smooth on any computer. The map view keeps its last picture while the video is made.

extern draw::Point gViewSizeForced;  // (shell_sdl.inc: the map view's size while it is not 0)

// The map view while a frame of the video is drawn: the video's picture, size and camera in place of the window's.
struct TimelineVideoView {
    SDL_GPUTexture* tex = nullptr;
    int w = 0, h = 0;                       // the picture's size (`tex`: made by drawMapFrame)
    int texW = 0, texH = 0;
    float camX = 0, camY = 0, zoom = 1;
    void swap() {
        std::swap(tex, gMapTex), std::swap(texW, gMapW), std::swap(texH, gMapH);
        std::swap(camX, gState.camX), std::swap(camY, gState.camY), std::swap(zoom, gState.zoom);
        std::swap(gameView_, gState.gameView), std::swap(mouseIn_, gState.mouseIn), std::swap(preview_, gVarPreview);
        gViewSizeForced = gViewSizeForced.x ? draw::Point{0, 0} : draw::Point{w, h};  // (shellViewSize)
    }

private:
    bool gameView_ = false, mouseIn_ = false;
    std::vector<std::pair<int, uint16_t>> preview_;
};

class TimelineVideoJob final : public MapImageJob {
public:
    static constexpr int kFps = 60, kEndMs = 1500;

    explicit TimelineVideoJob(const fs::path& file) : file_(file), part_(file) {
        std::error_code ec;  // (a name that no file has)
        for (int k = 1; k == 1 || fs::exists(part_, ec); ++k)
            part_ = file.parent_path() / (file.stem().wstring() + (k > 1 ? L"-" + std::to_wstring(k) : std::wstring()) + L".part.mp4");
    }
    ~TimelineVideoJob() override {
        const bool written = writer_ != nullptr;
        writer_.reset();
        std::error_code ec;
        if (written) fs::remove(part_, ec);
        if (tb_) SDL_ReleaseGPUTransferBuffer(gDevice, tb_);
        if (view_.tex) SDL_ReleaseGPUTexture(gDevice, view_.tex);
        if (!started_) return;
        gVideoSound = {};
        timelineNow();
        gTimelineVideo = false, gTimelineFollow = {};
        animClockEnd();
        gRenderer->setLoadBudget(30);
        gMapEd = nullptr;  // (the next frame of the map gives the renderer its terrain again)
        if (timelineAble() && at_ >= 0) timelineSeek(at_);
        gState.dirty = true;
        timelineRepaint();
    }

    bool start(std::string& err) {
        const MapHistory* h = timelineHistory();
        if (!h || !h->size() || !timelineAble()) return err = "The map has no history.", false;
        ed_ = gState.ed.get(), open_ = ed_->openMark();
        at_ = timelinePast() ? timelineAt(*h) : -1;
        entries_ = int(h->size());
        view_.w = 1920, view_.h = 1080;
        stardraft::VideoWriter::Format f;
        f.width = view_.w, f.height = view_.h, f.fps = kFps, f.bitsPerSecond = 10'000'000, f.sound = timelineImmersive();
        SDL_GPUTransferBufferCreateInfo bi{};
        bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        bi.size = uint32_t(view_.w * view_.h * 4);
        tb_ = SDL_CreateGPUTransferBuffer(gDevice, &bi);
        if (!tb_) return err = std::string("The graphics device could not make the picture: ") + SDL_GetError(), false;
        writer_ = stardraft::VideoWriter::open(part_, f, err);
        if (!writer_) return false;
        // The camera: the part of the map in the view, or with Follow edits the whole map at first (frame).
        int w = 0, vh = 0;
        shellViewSize(w, vh);
        whole_ = gDock.timelineFollow || w <= 0 || vh <= 0 || gState.zoom <= 0;
        if (!whole_) {
            view_.zoom = gState.zoom * std::min(float(view_.w) / float(w), float(view_.h) / float(vh));
            view_.camX = gState.camX + float(w) / 2 / gState.zoom - float(view_.w) / 2 / view_.zoom;
            view_.camY = gState.camY + float(vh) / 2 / gState.zoom - float(view_.h) / 2 / view_.zoom;
        }
        timelineNow();
        started_ = true, gTimelineVideo = true, gVideoSound.on = f.sound;
        begin_ = gAnimClock = animNowMs();
        timelinePlay();
        return gTimeline.playing || (err = "The history is damaged", false);
    }

    int parts() const override { return entries_ + 1; }
    int done() const override { return ended_ ? parts() : end_ ? entries_ : std::clamp(gTimeline.at, 0, entries_); }

    bool step(std::string& err) override {
        const auto from = std::chrono::steady_clock::now();
        do {
            if (gState.ed.get() != ed_ || !ed_->isOpen() || ed_->openMark() != open_ || !timelineAble()) return err = "The map changed.", false;
            if (!frame(err)) return false;
        } while (!ended_ && std::chrono::steady_clock::now() - from < std::chrono::milliseconds(40));
        return true;
    }
    bool finish(std::string& err) override {
        if (!writer_->finish(err)) return false;
        writer_.reset();
        std::error_code ec;
        fs::rename(part_, file_, ec);
        if (!ec) return true;
        fs::remove(part_, ec);
        return err = "The file cannot be written.", false;
    }
    int frames() const { return n_; }

private:
    bool frame(std::string& err) {
        TimelineState& t = gTimeline;
        struct Swapped {
            TimelineVideoView& v;
            explicit Swapped(TimelineVideoView& view) : v(view) { v.swap(); }
            ~Swapped() { v.swap(); }
        } swapped(view_);
        if (t.want >= 0 && t.playing) return timelineFrame(true), true;  // (the way back to the start: a part of it each time)
        if (!n_ && whole_) {
            const stardraft::HistoryLook::On past(*gState.ed, timelineLook());  // (its size at the start)
            gState.zoom = fitZoom(gState, view_.w, view_.h);
            gState.camX = gState.ed->width() * 16.0f - float(view_.w) / 2 / gState.zoom, gState.camY = gState.ed->height() * 16.0f - float(view_.h) / 2 / gState.zoom;
        }
        const uint64_t was = std::exchange(gAnimClock, begin_ + uint64_t(n_) * 1000 / kFps);
        timelineFrame(true);
        if (!t.playing) {
            if (t.at < entries_) return err = "The history is damaged", false;
            if (!end_) end_ = gAnimClock;
            timelineFollowStep(double(gAnimClock - was), true);
        }
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gDevice);
        if (!cmd) return err = std::string("The graphics device could not make the picture: ") + SDL_GetError(), false;
        gRenderer->setLoadBudget(1e9);  // (each image at once: a picture is not drawn again)
        drawMapFrame(cmd, view_.w, view_.h);
        if (!gMapTex) {
            SDL_CancelGPUCommandBuffer(cmd);
            return err = "The graphics device could not draw the map.", false;
        }
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion src{};
        src.texture = gMapTex, src.w = uint32_t(view_.w), src.h = uint32_t(view_.h), src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = tb_;
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);
        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (fence) SDL_WaitForGPUFences(gDevice, true, &fence, 1), SDL_ReleaseGPUFence(gDevice, fence);
        const uint8_t* p = static_cast<const uint8_t*>(SDL_MapGPUTransferBuffer(gDevice, tb_, false));
        if (!p) return err = "The graphics device could not give the picture back.", false;
        std::vector<uint8_t> pixels(p, p + size_t(view_.w) * size_t(view_.h) * 4);
        SDL_UnmapGPUTransferBuffer(gDevice, tb_);
        std::vector<float> sound;
        if (gVideoSound.on) sound = gVideoSound.take(size_t(stardraft::VideoWriter::kRate / kFps));
        ++n_;
        if (!writer_->add(std::move(pixels), gRenderer->colorFormat() == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, std::move(sound)))
            return writer_->finish(err), err = err.empty() ? "The file cannot be written." : err, false;
        ended_ = end_ && gAnimClock - end_ >= uint64_t(kEndMs);
        return true;
    }

    fs::path file_, part_;
    TimelineVideoView view_;
    std::unique_ptr<stardraft::VideoWriter> writer_;
    SDL_GPUTransferBuffer* tb_ = nullptr;
    const Editor* ed_ = nullptr;
    uint64_t open_ = 0, begin_ = 0, end_ = 0;  // (the clock at the first frame, and at the playback's end)
    int entries_ = 0, n_ = 0, at_ = -1;        // (n_: the frames; at_: the state that showed before)
    bool whole_ = false, started_ = false, ended_ = false;
};

// The strip's menu > Export video.
void sdlExportTimelineVideo() {
    if (!gRoot || !timelineHistory() || !timelineAble()) return;
    timelinePause();
    Editor* const ed = gState.ed.get();
    ShellFilePick p;
    p.title = tr(L"Export video"), p.save = true, p.defaultExtension = L"mp4";
    p.filters = {{tr(L"MP4 videos (*.mp4)"), L"*.mp4"}};
    p.fileName = (ed->path().empty() ? std::wstring(L"map") : ed->path().stem().wstring()) + L".mp4";
    const fs::path file = shellPickFile(p);
    if (file.empty() || gState.ed.get() != ed) return;
    std::string err;
    auto job = std::make_unique<TimelineVideoJob>(file);
    const int r = job->start(err) ? runMapImageJob(*gRoot, *job, file.filename().wstring(), err, L"Export video") : kMapImageFailed;
    const int frames = job->frames();
    job.reset();
    if (r == kMapImageCancel) return setMessage(tr(L"Canceled the video export"));
    if (r != kMapImageDone) return shellErrorBox(tr(widen(err)), tr(L"Could not export the video"));
    if (gSilent) std::printf("timeline video: %d frames\n", frames);
    setMessage(tr(L"Exported ") + file.filename().wstring());
}
