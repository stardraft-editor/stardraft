// Feedback (portable, core.inc): the dialog that "Report feedback on ..." opens. The text box (kit text field, several
// lines), the Send and Cancel buttons (kit buttons), and the painted rest: the glyph and the title, the note, the Discord
// link, the spinner while the feedback goes, and the thank-you with the issue's link. Send keeps the dialog open: the
// host writes the feedback and sends it (on a thread), then tells the view the result (done). Ctrl+Enter sends, Escape
// closes. The host (feedback.inc on Windows) writes and sends the files, opens the links and closes the window.
// Add screenshot (left of Send) takes a picture through the host and opens the screenshot dialog (views_screenshot.inc),
// where the user draws on it; Attach puts it in the dialog, and Send gives it to the host with the text.

// The program's part of the feedback dialog (feedback.inc).
class FeedbackView;
class FeedbackHost {
public:
    virtual ~FeedbackHost() = default;
    // Writes the feedback and sends it: the host calls the view's done() when it is sent, or kept to go at the next start.
    virtual void send(FeedbackView& v, const std::wstring& typed) = 0;
    // The Discord server's link, and the issue's page (after Send).
    virtual void openDiscord() = 0;
    virtual void openIssue(const std::wstring& page) = 0;
    // Closes the dialog (Cancel, Close, Escape, the close box of the window).
    virtual void close() = 0;
    // The dialog's spinner: the host runs `run` after `ms` (the view asks again while it spins).
    virtual int timer(int ms, std::function<void()> run) = 0;
    virtual void cancelTimer(int id) = 0;
    // The screenshot (views_screenshot.inc): the StarDraft window, or the whole screen where wholeScreen() says it can.
    // False: no picture.
    virtual bool takeScreenshot(bool wholeScreen, FeedbackPicture& out) { return (void)wholeScreen, (void)out, false; }
    virtual bool wholeScreen() const { return false; }
    // The most room the screenshot's dialog takes (the program's window), in pixels.
    virtual draw::Point screenshotRoom() const { return {scale(1200), scale(800)}; }
};

class FeedbackView final : public draw::View {
public:
    FeedbackView(FeedbackHost& host, std::wstring on) : host_(host), on_(std::move(on)) {
        text_.setMultiline(true), text_.setWrap(true);
        text_.setMaxLength(20000);  // (the most a feedback issue takes: a longer text would not be sent)
        text_.onChange = [this] {
            send_.setEnabled(!text_.text().empty());
            invalidate();
        };
        text_.onEnter = [this] {  // Ctrl+Enter: Send, as the button does when there is text
            if (send_.enabled()) doSend();
        };
        add(text_, {0, 0, 0, 0});
        send_.setText(L"Send"), send_.setTone(stardraft::kit::Tone::Primary), send_.setEnabled(false);
        send_.onClick = [this] { doSend(); };
        cancel_.setText(L"Cancel");
        cancel_.onClick = [this] {
            if (stage_ == 0) typed_ = text_.text();
            host_.close();
        };
        add(send_, {0, 0, 0, 0}), add(cancel_, {0, 0, 0, 0});
        // The links are Tab stops too (Enter and Space open them), in the order of the screen: tabChildren.
        discordStop_.press = [this] { host_.openDiscord(); };
        discordStop_.name = L"StarDraft Discord server";
        issueStop_.press = [this] {
            if (!page_.empty()) host_.openIssue(page_);
        };
        issueStop_.name = L"Open it on GitHub";
        add(discordStop_, {0, 0, 0, 0}), add(issueStop_, {0, 0, 0, 0});
        issueStop_.setVisible(false);
        // The screenshot: Add screenshot (the window, or the whole screen when the box is on); once there, its picture
        // (a click draws on it again), Take again and Remove.
        shotAdd_.setText(tr(L"Add screenshot"));
        shotAdd_.onClick = [this] { takeShot(); };
        shotAgain_.setText(tr(L"Take again"));
        shotAgain_.onClick = [this] { takeShot(); };
        shotRemove_.setText(tr(L"Remove"));
        shotRemove_.onClick = [this] { removeShot(); };
        shotWhole_.setLabel(tr(L"Whole screen"));
        thumbStop_.press = [this] { editShot(); };
        thumbStop_.name = tr(L"Draw on the screenshot");
        add(shotAdd_, {0, 0, 0, 0}), add(shotAgain_, {0, 0, 0, 0}), add(shotRemove_, {0, 0, 0, 0}), add(shotWhole_, {0, 0, 0, 0}), add(thumbStop_, {0, 0, 0, 0});
        shotAgain_.setVisible(false), shotRemove_.setVisible(false), thumbStop_.setVisible(false), shotWhole_.setVisible(false);
    }
    std::vector<draw::View*> tabChildren() const override {
        auto* self = const_cast<FeedbackView*>(this);
        return {&self->text_, &self->issueStop_, &self->discordStop_, &self->shotAdd_, &self->thumbStop_, &self->shotAgain_, &self->shotRemove_,
                &self->shotWhole_, &self->send_, &self->cancel_};
    }

    // The text the user typed (the self-test reads it), and the state of the dialog.
    const std::wstring& on() const { return on_; }
    std::wstring place;  // where that is (the window and the parts around it): after the title, and in the report
    stardraft::kit::TextField& textField() { return text_; }
    std::wstring typed() const { return typed_.empty() ? text_.text() : typed_; }
    int stage() const { return stage_; }  // 0 typing, 1 sending, 2 done
    const std::wstring& page() const { return page_; }
    bool sendShown() const { return stage_ == 0; }
    bool issueShown() const { return stage_ == 2 && !issue_.empty(); }
    // The attached screenshot (with the user's strokes), or null.
    const FeedbackPicture* screenshot() const { return shot_.empty() ? nullptr : &shot_; }
    // Tests: a screenshot attached as it is.
    void setScreenshot(FeedbackPicture p) {
        shot_ = std::move(p);
        shotChanged();
    }

    // The host's result: sent (number: the issue's number) or kept for the next start.
    void done(bool sent, long number, const std::wstring& page) {
        if (stage_ != 1) return;
        stopSpin();
        stage_ = 2;
        if (sent) {
            status_ = tr(L"Thank you for your feedback.");
            page_ = page;
            issue_ = number > 0 ? tr(L"Open it on GitHub (#") + std::to_wstring(number) + L")" : std::wstring();
        } else {
            status_ = L"Could not send the feedback now. It is sent at the next start.";
        }
        cancel_.setText(L"Close");
        invalidate();
    }
    // The host shows the sending state (before the thread answers) or a kept result at once.
    void sending(const std::wstring& status) {
        typed_ = text_.text();
        stage_ = 1;
        status_ = status;
        send_.setEnabled(false);
        cancel_.focus();  // the text box goes hidden: the keys (Enter, Space) go to Close, as before
        startSpin();
        invalidate();
    }
    // Sets the status and the stage at once (a build without a token, the tests).
    void showStatus(const std::wstring& status) {
        status_ = status;
        invalidate();
    }
    // Tests: the text the user typed, and the spinner's dot.
    void setTyped(const std::wstring& t) {
        text_.setText(t);
        send_.setEnabled(!t.empty());
    }
    void setSpin(int s) { spin_ = s % 8; }

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return false;
        if (e.kind == draw::MouseKind::Down && e.button == 0) {
            if (discordRect_.contains(e.pt)) return host_.openDiscord(), true;
            if (issueRect_.contains(e.pt) && !page_.empty()) return host_.openIssue(page_), true;
            if (thumbRect_.contains(e.pt) && !shot_.empty()) return editShot(), true;
        }
        return false;
    }
    std::wstring tip(draw::Point pt) override { return thumbRect_.contains(pt) && !shot_.empty() ? tr(L"Draw on the screenshot") : std::wstring(); }
    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Escape) return host_.close(), true;
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override {
        return discordRect_.contains(pt) || (issueRect_.contains(pt) && !page_.empty()) || (thumbRect_.contains(pt) && !shot_.empty()) ? draw::Cursor::Hand
                                                                                                                                       : draw::Cursor::Arrow;
    }

    ~FeedbackView() override { stopSpin(); }

private:
    void doSend() {
        const std::wstring t = text_.text();
        if (t.empty() || stage_ != 0) return;
        typed_ = t;
        host_.send(*this, t);  // the host calls sending() and done()
    }
    void startSpin() {
        stopSpin();
        spinTimer_ = host_.timer(90, [this] {
            spin_ = (spin_ + 1) % 8;
            invalidate();
            if (stage_ == 1) startSpin();
        });
    }
    void stopSpin() {
        if (spinTimer_ >= 0) host_.cancelTimer(spinTimer_), spinTimer_ = -1;
    }
    // Add screenshot and Take again: the host's picture, then the dialog that draws on it; Attach keeps it.
    void takeShot() {
        if (stage_ != 0) return;
        FeedbackPicture p;
        // (Take again takes the same kind of picture: the box is hidden while one is attached)
        if (shot_.empty()) shotWholeLast_ = host_.wholeScreen() && shotWhole_.on();
        if (!host_.takeScreenshot(shotWholeLast_, p) || p.empty()) return;
        feedbackPictureShrink(p, kFeedbackPictureMax);
        const draw::Point room = host_.screenshotRoom();
        if (!runScreenshotPaint(*this, p, room.x, room.y)) return;
        shot_ = std::move(p);
        shotChanged();
        shotAgain_.focus();  // (Add screenshot goes hidden: the keyboard goes to the button in its place)
    }
    // A click on the attached picture: more strokes on it.
    void editShot() {
        if (stage_ != 0 || shot_.empty()) return;
        FeedbackPicture p = shot_;
        const draw::Point room = host_.screenshotRoom();
        if (!runScreenshotPaint(*this, p, room.x, room.y)) return;
        shot_ = std::move(p);
        shotChanged();
    }
    void removeShot() {
        shot_ = {};
        shotChanged();
        shotAdd_.focus();
    }
    void shotChanged() {
        thumb_ = draw::Bitmap();
        if (!shot_.empty()) feedbackPictureBitmap(shot_, scale(72), scale(stardraft::kit::kButtonH), thumb_);
        invalidate();
    }

    FeedbackHost& host_;
    std::wstring on_;
    stardraft::kit::TextField text_;
    stardraft::kit::Button send_, cancel_;
    std::wstring typed_, status_, page_, issue_;
    int stage_ = 0;
    bool focused_ = false;  // the text box got the keyboard (on the first paint in a window)
    int spin_ = 0;
    int spinTimer_ = -1;
    draw::Rect discordRect_{}, issueRect_{}, statusRect_{};
    PartStop discordStop_, issueStop_;  // the links' Tab stops (item_focus.inc)
    stardraft::kit::Button shotAdd_, shotAgain_, shotRemove_;
    stardraft::kit::CheckBox shotWhole_;
    PartStop thumbStop_;  // the attached picture's Tab stop (Enter draws on it)
    FeedbackPicture shot_;
    draw::Bitmap thumb_;
    draw::Rect thumbRect_{};
    bool shotWholeLast_ = false;  // the attached picture is of the whole screen (Take again takes one again)
    // A link's stop at its place (only when it moved: a frame change paints again).
    static void placeStop(PartStop& s, draw::Rect r, bool shown) {
        if (s.visible() != shown) s.setVisible(shown);
        if (shown) s.setFrame(r);
    }
};

void FeedbackView::paint(draw::Canvas& c) {
    if (!focused_ && host()) focused_ = true, text_.focus();  // the text box has the keyboard when the dialog opens
    const int pad = scale(stardraft::kit::kDialogPad), w = scale(560), editH = scale(176), bh = scale(stardraft::kit::kButtonH);
    const int W = width(), H = height();
    c.fill({0, 0, W, H}, kBg);
    // The glyph and the title ("Feedback on <the thing>").
    c.icon({pad, pad + scale(1), pad + scale(20), pad + scale(21)}, int(kFeedbackIcon), kFeedback, scale(16));  // (on the title's line)
    const std::wstring title = tr(L"Feedback on ") + on_;
    c.text({pad + scale(26), pad + scale(1), pad + w, pad + scale(21)}, title, kText, draw::kMiddle | draw::kEllipsis);
    if (const int x = pad + scale(26) + c.measure(title) + scale(12); !place.empty() && x < pad + w - scale(60))  // (dim, in the room after it)
        c.text({x, pad + scale(1), pad + w, pad + scale(21)}, place, kDim, draw::kMiddle | draw::kEllipsis);
    int y = pad + scale(24);
    if (stage_ == 0) {  // what to write (the box's height less its line: the dialog keeps its size)
        c.text({pad, y, pad + w, y + scale(20)}, tr(L"Describe the issue and what you expect instead."), kText, draw::kMiddle | draw::kEllipsis);
        y += scale(24);
    } else {
        y += scale(24);
    }
    const draw::Rect editR{pad, y, pad + w, y + editH};
    const bool typing = stage_ == 0;
    if (typing) {
        if (text_.visible() != true) text_.setVisible(true);
        text_.setFrame(editR);
    } else if (text_.visible()) {
        text_.setVisible(false);
    }
    // After Send: the status (with the spinner at its left) and the issue's link, where the text box was.
    statusRect_ = {pad + scale(28), y + editH / 2 - scale(22), pad + w, y + editH / 2 - scale(2)};
    const draw::Rect issueR{pad + scale(28), y + editH / 2 + scale(2), pad + w, y + editH / 2 + scale(22)};
    if (!typing) {
        c.text(statusRect_, status_, kText, draw::kMiddle | draw::kEllipsis);
        if (stage_ == 1) {  // the spinner: 8 dots in a ring, one lit, left of the status
            const int cx = statusRect_.left - scale(16), cy = (statusRect_.top + statusRect_.bottom) / 2, rr = scale(8), dot = std::max(1, scale(1));
            for (int i = 0; i < 8; ++i) {
                const double a = i * 3.14159265 / 4;
                const int x = cx + int(std::lround(rr * std::cos(a))), yy = cy + int(std::lround(rr * std::sin(a)));
                const int age = (spin_ - i + 8) % 8;  // 0: lit
                c.fill({x - dot, yy - dot, x + dot + 1, yy + dot + 1}, age == 0 ? kAccent : age < 3 ? kDim : kBorderStrong);
            }
        }
        if (stage_ == 2 && !issue_.empty()) {
            issueRect_ = issueR;
            c.text(issueR, issue_, page_.empty() ? kText : kAccent, draw::kMiddle | draw::kEllipsis);
        } else {
            issueRect_ = {};
        }
    } else {
        issueRect_ = {};
    }
    y += editH + scale(8);
    // The note.
    c.text({pad, y, pad + w, y + scale(36)},
           L"Feedback is anonymous. It goes on the StarDraft Discord server for review. Do not include sensitive or private information. Ctrl+Enter sends it.",
           kDim, draw::kWrap);
    y += scale(38);
    // The Discord link: its width is its text's.
    const std::wstring discord = tr(L"StarDraft Discord server");
    discordRect_ = {pad, y, pad + c.measure(discord) + scale(4), y + scale(20)};
    c.text(discordRect_, discord, kAccent, draw::kMiddle);
    placeStop(discordStop_, discordRect_, true);
    placeStop(issueStop_, issueRect_, !issueRect_.empty() && !page_.empty());
    y += scale(20) + scale(20);
    // Send and Cancel, at the right edge: Cancel last, Send one gap to its left.
    const int cw = cancel_.preferredWidth(c), sw = send_.preferredWidth(c), gap = scale(stardraft::kit::kButtonGap);
    const draw::Rect cr{pad + w - cw, y, pad + w, y + bh};
    const draw::Rect sr{cr.left - gap - sw, y, cr.left - gap, y + bh};
    send_.setVisible(stage_ == 0), cancel_.setVisible(true);
    if (stage_ == 0) {
        send_.setFrame(sr);
    }
    cancel_.setFrame(cr);
    // The screenshot's controls at the left edge of the same row, while the feedback is not sent.
    const bool typingShot = stage_ == 0, has = typingShot && !shot_.empty();
    auto shown = [](draw::View& v, bool on) {
        if (v.visible() != on) v.setVisible(on);
    };
    shown(shotAdd_, typingShot && shot_.empty()), shown(shotAgain_, has), shown(shotRemove_, has);
    shown(shotWhole_, typingShot && shot_.empty() && host_.wholeScreen());
    int x = pad;
    thumbRect_ = {};
    if (has && thumb_.width() > 0) {
        thumbRect_ = {x, y + (bh - thumb_.height()) / 2, x + thumb_.width(), y + (bh - thumb_.height()) / 2 + thumb_.height()};
        c.bitmap(thumb_, {0, 0, thumb_.width(), thumb_.height()}, thumbRect_, true);
        c.frame(thumbRect_, kBorderStrong);
        x = thumbRect_.right + gap;
    }
    placeStop(thumbStop_, thumbRect_, has && !thumbRect_.empty());
    auto put = [&](stardraft::kit::Button& b) {
        if (!b.visible()) return;
        const int bw = b.preferredWidth(c);
        b.setFrame({x, y, x + bw, y + bh});
        x += bw + gap;
    };
    put(shotAdd_), put(shotAgain_), put(shotRemove_);
    if (shotWhole_.visible()) {
        const int ww = shotWhole_.preferredWidth(c);
        shotWhole_.setFrame({x + gap, y, x + gap + ww, y + bh});
    }
}
