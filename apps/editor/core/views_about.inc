// Help > About StarDraft (portable, core.inc): a header with the app icon, the name and the version; the thanks in a card
// (with links to IsomTerrain and the EUD tools); the Blizzard notice; and a bar at the bottom with the Discord server, the
// GitHub repository and Close. The content is a view (AboutView) in a Dialog
// window that a host opens with Host::openWindow (one window; it does not stop the program). The Windows host is
// about.inc; the SDL program opens it from sdl_menus.inc.
//
// The links open in the browser (shellOpenUrl); the Close button and Esc or Enter close the window.
//
// A click on the logo: it squashes and springs back, and bits fly out of it with a sound. It changes nothing.

// The program's Discord server and GitHub repository (crash.inc's kRepo is the same repository).
inline const wchar_t* const kDiscordInvite = L"https://discord.gg/JBMCwSRJBm";

// The kind of the program's build, after the build time: a debug build is much slower (its numbers are not the
// release's).
inline std::wstring buildKind() {
#ifdef NDEBUG
    return tr(L"release build");
#else
    return tr(L"debug build");
#endif
}

class AboutView final : public draw::View {
public:
    struct Link {
        draw::Rect rc;
        std::wstring url;
    };
    std::vector<Link> links;  // from the last paint: the thanks' names and projects, the repository, Discord
    draw::Rect closeRc;
    int hot = -1;  // link index, or -2 for Close
    std::function<void()> closed;  // the view closed its window (Close, Esc, Enter)
    draw::Rect logoRc;  // from the last paint

    // The logo's click: when it started (animNowMs, 0: none), and the bits that fly.
    struct Bit {
        float x, y, vx, vy, size;
        COLORREF color;
    };
    uint64_t popStart = 0;
    std::vector<Bit> bits;
    uint64_t lastTick = 0;
    static constexpr uint64_t kPopMs = 450;

    // The window's size at 100 % (the longest translation fits).
    static draw::Point size() { return {scale(648), scale(658)}; }

    void paint(draw::Canvas& c) override {
        using draw::Color;
        using draw::Font;
        using draw::FontDesc;
        using draw::Rect;
        const int w = width(), h = height(), edge = scale(24), right = w - edge;
        c.fill({0, 0, w, h}, kBg);
        links.clear();
        const Font uiFont = c.font({});
        const Font before = c.setFont(uiFont);

        // The header: the icon at the left; the name, what the program is and the version beside it.
        const int headH = scale(144), px = scale(96);
        c.fill({0, 0, w, headH}, kPanel);
        c.fill({0, headH - 1, w, headH}, kBorder);
        logoRc = {edge, (headH - px) / 2, edge + px, (headH + px) / 2};
        {  // (after a click: squashed, then it springs up and settles, about its foot)
            const uint64_t now = animNowMs();
            float sx = 1, sy = 1;
            if (popStart && now - popStart < kPopMs) {
                const float t = float(now - popStart), a = 0.3f * std::exp(-t / 110.0f) * std::cos(t * 6.2831853f / 240.0f);
                sx = 1 + a * 0.6f, sy = 1 - a;
            }
            const int dw = int(float(px) * sx), dh = int(float(px) * sy), cx = (logoRc.left + logoRc.right) / 2;
            c.resourceIcon({cx - dw / 2, logoRc.bottom - dh, cx + dw / 2, logoRc.bottom}, 1, std::max(dw, dh));
        }
        {
            const int x = logoRc.right + edge;
            int y = logoRc.top;
            FontDesc title;  // the UI font at twice its height, semibold
            title.px = -shellUiFontLfHeight() * 2, title.weight = 600;
            c.setFont(c.font(title));
            c.text({x, y, right, y + scale(44)}, L"StarDraft 2", kText, draw::kMiddle);
            c.setFont(uiFont);
            y += scale(48);
            c.text({x, y, right, y + scale(22)}, L"Edit StarCraft maps and EUD projects", kText, draw::kMiddle | draw::kEllipsis);
            y += scale(24);
            c.text({x, y, right, y + scale(22)}, L"v" + shellVersion() + L"  \x00B7  " + (shellBuildStamp().empty() ? L"" : shellBuildStamp() + L"  \x00B7  ") + buildKind(),
                   kDim, draw::kMiddle | draw::kEllipsis);
        }

        // The thanks: the program StarDraft 2 is named after, and the projects it is built on; a row for each in a card.
        int y = headH + scale(14);
        c.text({edge, y, right, y + scale(26)}, L"Thanks", kText, draw::kMiddle);
        y += scale(32);
        const int cardTop = y, rowPad = scale(9), lineH = scale(20), tx = edge + scale(16), textRight = right - scale(16);
        // The rows' heights first (the card is under them): the first text wraps, the row of IsomTerrain has two lines.
        const std::wstring camelot = tr(L"Camelot Systems, for the original StarDraft (1998), which started the StarCraft modding scene.");
        const int camelotH = std::max(lineH, c.measureBox(camelot, textRight - tx, draw::kWrap).y + scale(2));
        const int one = lineH + 2 * rowPad, mods = gameMods() ? one : 0, rowH[7] = {camelotH + 2 * rowPad, one + lineH, one, one, mods, one, one};
        int cardH = 0;
        for (const int rh : rowH) cardH += rh;
        kitpaint::drawBox(c, {edge, cardTop, right, cardTop + cardH}, kPanel, kBorder);
        for (int k = 0, ly = cardTop; k < 6; ++k) ly += rowH[k], rowH[k] ? c.fill({edge + 1, ly, right - 1, ly + 1}, kRowLine) : void();
        c.text({tx, y + rowPad, textRight, y + rowPad + camelotH}, camelot, kText, draw::kWrap);
        y += rowH[0];
        linkLine(c, {tx, y + rowPad, textRight, y + rowPad + lineH}, L"Justin F, for IsomTerrain, the isometric terrain",
                 {{L"Justin F", L"https://github.com/TheNitesWhoSay"}, {L"IsomTerrain", L"https://github.com/TheNitesWhoSay/IsomTerrain"}});
        c.text({tx, y + rowPad + lineH, textRight, y + rowPad + 2 * lineH}, L"IsomTerrain: Copyright (c) 2023 Justin F (MIT License)", kDim,
               draw::kMiddle | draw::kEllipsis);
        y += rowH[1];
        linkLine(c, {tx, y + rowPad, textRight, y + rowPad + lineH}, L"Armoha, for euddraft and eudplib, which power the EUD maps",
                 {{L"Armoha", L"https://github.com/armoha"}, {L"euddraft", L"https://github.com/armoha/euddraft"},
                  {L"eudplib", L"https://github.com/armoha/eudplib"}});
        y += rowH[2];
        linkLine(c, {tx, y + rowPad, textRight, y + rowPad + lineH}, L"Buizz, for EUD Editor 3 and its EUD logic",
                 {{L"Buizz", L"https://github.com/Buizz"}, {L"EUD Editor 3", L"https://github.com/Buizz/EUD-Editor-3"}});
        y += rowH[3];
        if (mods) linkLine(c, {tx, y + rowPad, textRight, y + rowPad + lineH}, L"Neive, for Samase and Tatti 3, which make the game mods possible",
                 {{L"Neive", L"https://github.com/neivv"}, {L"Tatti 3", L"https://github.com/neivv/tatti3"}});
        y += rowH[4];
        linkLine(c, {tx, y + rowPad, textRight, y + rowPad + lineH}, L"ayylmao, for bwterraingen, the method of Remix, and scmscx.com, the map archive",
                 {{L"bwterraingen", L"https://github.com/zzlk/bwterraingen"}, {L"scmscx.com", L"https://scmscx.com/"}});
        y += rowH[5];
        linkLine(c, {tx, y + rowPad, textRight, y + rowPad + lineH}, L"StarDraft 2 Contributors, for their work on the program",
                 {{tr(L"StarDraft 2 Contributors"), L"https://github.com/" + std::wstring(kIssueRepo) + L"/graphs/contributors"}});
        y += rowH[6];

        // Not a Blizzard product, and it needs the game's files.
        y += scale(16);
        for (const wchar_t* t : {L"StarDraft 2 is a fan-made tool. Blizzard Entertainment did not make, approve or endorse it.",
                                 L"It needs an installation of StarCraft to work.", L"StarCraft is a trademark of Blizzard Entertainment."}) {
            const std::wstring line = tr(t);
            const int lh = c.measureBox(line, right - edge, draw::kWrap).y + scale(3);  // (room for the last line's descenders)
            c.text({edge, y, right, y + lh}, line, kDim, draw::kWrap);
            y += lh;
        }

        // The bar at the bottom: the Discord server and the repository (as on the start page), and Close.
        const int bh = scale(stardraft::kit::kButtonH), pad = scale(stardraft::kit::kDialogPad), barTop = h - bh - 2 * pad;
        c.fill({0, barTop, w, h}, kPanel);
        c.fill({0, barTop, w, barTop + 1}, kBorder);
        const int by = barTop + pad;
        auto community = [&](int left, const std::wstring& text, UiIcon icon, const std::wstring& url, bool boxed) {
            const Rect r{left, by, left + scale(12 + 16 + 8) + c.measure(text) + scale(14), by + bh};
            const bool over = hot == int(links.size());
            if (boxed) kitpaint::drawBox(c, r, over ? kCtlHot : kCtl, over ? kBorderHot : kBorder);
            else if (over) kitpaint::drawBox(c, r, kCtlHot, draw::kNone);
            const Color col = boxed || over ? kText : kDim;
            c.icon({r.left + scale(12), r.top, r.left + scale(28), r.bottom}, int(icon), col, scale(16));
            c.text({r.left + scale(36), r.top, r.right, r.bottom}, text, col, draw::kMiddle);
            links.push_back({r, url});
            return r.right;
        };
        const int next = community(edge, tr(L"Join Discord"), UiIcon::Discord, kDiscordInvite, true);
        community(next + scale(8), L"GitHub", UiIcon::Link, L"https://github.com/" + std::wstring(kIssueRepo), false);
        closeRc = {right - std::max(scale(96), kitpaint::buttonWidth(c, tr(L"Close"))), by, right, by + bh};
        kitpaint::drawButtonFace(c, closeRc, L"Close", kitpaint::Tone::Primary, hot == -2 ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);

        for (const Bit& b : bits) {  // (over everything: they fly out of the header)
            const int s = std::max(1, int(b.size));
            c.fill({int(b.x) - s, int(b.y) - s, int(b.x) + s, int(b.y) + s}, b.color);
        }
        c.setFont(before);
    }

    // One line of the thanks in `box`: its names are links (underlined when the mouse is on them). A translation without
    // the names shows the text only.
    void linkLine(draw::Canvas& c, draw::Rect box, const std::wstring& english, const std::vector<std::pair<std::wstring, std::wstring>>& names) {
        const std::wstring line = tr(english);
        // The names where the line has them (a translation may have them in another order).
        std::vector<std::pair<size_t, size_t>> found;
        for (size_t k = 0; k < names.size(); ++k) found.push_back({line.find(names[k].first), k});
        std::sort(found.begin(), found.end());
        size_t end = 0;
        for (const auto& [f, k] : found) {
            if (f == std::wstring::npos || f < end) {  // (a name is not there, or two names overlap)
                c.text(box, line, kText, draw::kMiddle | draw::kEllipsis);
                return;
            }
            end = f + names[k].first.size();
        }
        int x = box.left;
        auto piece = [&](const std::wstring& text, draw::Color col, bool underline) {
            if (text.empty()) return draw::Rect{};
            draw::FontDesc d;
            d.underline = underline;
            const draw::Font of = c.setFont(c.font(d));
            const draw::Rect r{x, box.top, x + c.measure(text), box.bottom};
            c.text(r, text, col, draw::kMiddle);
            c.setFont(of);
            x = r.right;
            return r;
        };
        size_t at = 0;
        for (const auto& [f, k] : found) {
            piece(line.substr(at, f - at), kText, false);
            const draw::Rect r = piece(names[k].first, kAccent, hot == int(links.size()));
            links.push_back({r, names[k].second});
            at = f + names[k].first.size();
        }
        piece(line.substr(at), kText, false);
    }

    // A click on the logo: the pop, the bits and a sound.
    void logoClick() {
        const uint64_t now = animNowMs();
        popStart = lastTick = now;
        std::mt19937 rng{uint32_t(now)};
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        const COLORREF colors[] = {RGB(120, 230, 170), RGB(60, 170, 120), RGB(200, 255, 225), RGB(30, 110, 80)};  // (the logo's greens)
        bits.clear();
        const float cx = float(logoRc.left + logoRc.right) / 2, cy = float(logoRc.top + logoRc.bottom) / 2, r = float(logoRc.width()) * 0.4f;
        for (int i = 0; i < 48; ++i) {
            const float a = 6.2831853f * u(rng), d = r * (0.3f + 0.7f * u(rng)), speed = float(scale(160)) * (0.5f + u(rng));
            bits.push_back({cx + std::cos(a) * d, cy + std::sin(a) * d, std::cos(a) * speed, std::sin(a) * speed - float(scale(120)),
                            float(scale(2)) * (0.6f + u(rng)), colors[i % 4]});
        }
        fun::play(fun::Kind::Thunk, 1, 1, 0);
        tick();
    }
    void tick() {
        const uint64_t now = animNowMs();
        const float dt = std::min(0.05f, float(now - lastTick) / 1000);
        lastTick = now;
        for (Bit& b : bits) b.vy += float(scale(700)) * dt, b.x += b.vx * dt, b.y += b.vy * dt, b.size *= 1 - 1.6f * dt;
        std::erase_if(bits, [&](const Bit& b) { return b.size < 0.4f || b.y > float(height()); });
        invalidate();
        if (host() && (!bits.empty() || now - popStart < kPopMs)) host()->timer(16, [this] { tick(); });
    }

    int hitAt(draw::Point p) const {
        for (size_t i = 0; i < links.size(); ++i)
            if (links[i].rc.contains(p)) return int(i);
        return closeRc.contains(p) ? -2 : -1;
    }
    void setHot(int h) {
        if (h == hot) return;
        hot = h;
        invalidate();
    }
    // Closes the window the view is in.
    void close() {
        if (host()) host()->closeWindow(*this);
        if (closed) closed();
    }

    bool mouse(const draw::MouseEvent& e) override {
        switch (e.kind) {
        case draw::MouseKind::Move: setHot(hitAt(e.pt)); return true;
        case draw::MouseKind::Leave: setHot(-1); return true;
        case draw::MouseKind::Up: {
            if (e.button != 0) return false;
            const int h = hitAt(e.pt);
            if (h >= 0) shellOpenUrl(links[size_t(h)].url);
            else if (h == -2) close();
            else if (logoRc.contains(e.pt)) logoClick();
            return true;
        }
        default: return false;
        }
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.mods & draw::kAlt)) return false;
        if (e.key != draw::Key::Escape && e.key != draw::Key::Enter) return false;
        close();
        return true;
    }
    draw::Cursor cursor(draw::Point) override { return hot != -1 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
};
