    // map_repair_pathing: the search for tile edits (pathing_repair.cpp), its checks, and a new folder with the repaired map,
    // the plan, the checks and two pictures. In class McpServer (mcp.inc).

    static constexpr uint32_t kRepairMint = 0x62EDC1, kRepairGold = 0xFFBC66, kRepairCoral = 0xFF947A, kRepairBlue = 0x92BBFF, kRepairWhite = 0xEDF3EE, kRepairDim = 0xADBBB6;

    static Canvas repairCanvas(int w, int h) {
        Canvas c;
        c.img.width = w, c.img.height = h, c.img.rgba.assign(size_t(w) * size_t(h) * 4, 255);
        fillBox(c, 0, 0, w, h, 0x101819, 255);
        return c;
    }
    static void fillBox(Canvas& c, int l, int t, int r, int b, uint32_t rgb, int alpha) {
        for (int y = t; y < b; ++y)
            for (int x = l; x < r; ++x) c.blend(x, y, rgb, alpha);
    }
    static void disc(Canvas& c, double cx, double cy, double radius, uint32_t rgb) {
        for (int y = int(cy - radius); y <= int(cy + radius) + 1; ++y)
            for (int x = int(cx - radius); x <= int(cx + radius) + 1; ++x) {
                const double d = std::hypot(x - cx, y - cy);
                if (d < radius + 0.5) c.blend(x, y, rgb, int(255 * std::min(1.0, radius + 0.5 - d)));
            }
    }
    static void line(Canvas& c, double x0, double y0, double x1, double y1, uint32_t rgb, int width = 1) {
        const int steps = std::max(1, int(std::ceil(std::max(std::abs(x1 - x0), std::abs(y1 - y0)))));
        for (int i = 0; i <= steps; ++i) {
            const int x = int(std::lround(x0 + (x1 - x0) * i / steps)), y = int(std::lround(y0 + (y1 - y0) * i / steps));
            fillBox(c, x, y, x + width, y + width, rgb, 255);
        }
    }
    static void picture(Canvas& c, int x, int y, const Image& img) {
        for (int j = 0; j < img.height; ++j)
            for (int i = 0; i < img.width; ++i) {
                const uint8_t* p = &img.rgba[(size_t(j) * size_t(img.width) + size_t(i)) * 4];
                c.blend(x + i, y + j, uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2], 255);
            }
    }
    static int whole(const Json& j, const char* key) { return j.integer(key, 0); }

    // One start of one version: the ground around it with the region of its base, the trips and the edited tiles.
    static Image basePanel(Editor& ed, const Bytes& regions, const Json& base, const Json& edits, int side) {
        const int mapW = ed.width() * 32, mapH = ed.height() * 32, crop = std::min({704, mapW, mapH});
        const int left = std::min(std::max(0, (whole(base, "x") - crop / 2) / 8 * 8), mapW - crop), top = std::min(std::max(0, (whole(base, "y") - crop / 2) / 8 * 8), mapH - crop);
        RenderOptions o;
        o.left = left, o.top = top, o.right = left + crop, o.bottom = top + crop, o.zoom = double(side) / crop;
        Canvas c{render(ed, o)};
        const double scale = double(side) / crop;
        const auto X = [&](double x) { return int(std::lround((x - left) * scale)); };
        const auto Y = [&](double y) { return int(std::lround((y - top) * scale)); };
        const int stride = mapW / 8;
        const auto cell = [&](int x, int y) {
            const size_t i = (size_t(y) * size_t(stride) + size_t(x)) * 2;
            return i + 1 < regions.size() ? regions[i] | regions[i + 1] << 8 : 0;
        };
        const int region = whole(base, "region");
        for (int y = top / 8; y < (top + crop) / 8; ++y)
            for (int x = left / 8; x < (left + crop) / 8; ++x) {
                const int now = cell(x, y), l = X(x * 8), t = Y(y * 8), r = X(x * 8 + 8), b = Y(y * 8 + 8);
                if (region >= 0 && now == (32768 | (region + 1))) fillBox(c, l, t, r, b, kRepairMint, 46);
                if (x > left / 8 && now != cell(x - 1, y) && ((now | cell(x - 1, y)) & 32768)) fillBox(c, l, t, l + 1, b, 0xFFFFFF, 110);
                if (y > top / 8 && now != cell(x, y - 1) && ((now | cell(x, y - 1)) & 32768)) fillBox(c, l, t, r, t + 1, 0xFFFFFF, 110);
            }
        if (const Json* h = base.get("hall"); h && h->items.size() == 4) c.rect(X(h->items[0].n), Y(h->items[1].n), X(h->items[2].n), Y(h->items[3].n), kRepairBlue, 255, 2);
        if (const Json* routes = base.get("routes"))
            for (const Json& route : routes->items) {  // (the resource's kind and place, the worker's place at it and at the hall, its region)
                if (route.items.size() != 8) continue;
                const auto at = [&](size_t i) { return route.items[i].n; };
                const bool paired = at(7) >= 0 && int(at(7)) == region, reached = at(3) != 0 && at(4) != 0;
                const int x = X(reached ? at(3) : at(1)), y = Y(reached ? at(4) : at(2));
                if (paired) line(c, x, y, X(at(5)), Y(at(6)), 0x469282);
                disc(c, x, y, int(at(0)) == 188 ? 5 : 4, 0x101819);
                disc(c, x, y, int(at(0)) == 188 ? 4 : 3, paired ? kRepairMint : kRepairCoral);
            }
        for (const Json& e : edits.items) c.rect(X(whole(e, "x") * 32), Y(whole(e, "y") * 32), X(whole(e, "x") * 32 + 32), Y(whole(e, "y") * 32 + 32), kRepairGold, 255, 2);
        c.rect(0, 0, side - 1, side - 1, 0x52635F, 255, 1);
        return c.img;
    }
    static Image startsPicture(Editor& before, Editor& after, const Bytes& regionsBefore, const Bytes& regionsAfter, const Json& found) {
        std::vector<std::pair<Json, Json>> starts;
        const Json& a = *found.get("before")->get("starts");
        const Json& b = *found.get("after")->get("starts");
        for (size_t i = 0; i < a.items.size() && i < b.items.size(); ++i) starts.push_back({a.items[i], b.items[i]});
        const int half = before.height() * 16;
        std::sort(starts.begin(), starts.end(), [&](const auto& p, const auto& q) {
            const auto key = [&](const Json& s) { return std::tuple(whole(s, "y") >= half, whole(s, "x"), whole(s, "y")); };
            return key(p.first) < key(q.first);
        });
        const int side = 320, edge = 24, between = 16, cols = int(std::min<size_t>(2, std::max<size_t>(1, starts.size()))), block = side * 2 + between;
        const int row = side + 52, head = 74;
        Canvas c = repairCanvas(edge * 2 + cols * block + (cols - 1) * 36, head + int((starts.size() + size_t(cols) - 1) / size_t(cols)) * row + edge);
        c.text(edge, 18, "STARTING-BASE PATHFINDING", kRepairWhite, 4);
        int x = edge;
        for (const auto& [name, color] : {std::pair("COMMON REGION", kRepairMint), std::pair("OTHER TRIPS", kRepairCoral), std::pair("REGION EDGE", 0xFFFFFFu), std::pair("EDITED TILE", kRepairGold)}) {
            c.text(x, 52, name, color, 2);
            x += int(std::strlen(name)) * 8 + 24;
        }
        for (size_t i = 0; i < starts.size(); ++i) {
            const int bx = edge + int(i % size_t(cols)) * (block + 36), by = head + int(i / size_t(cols)) * row;
            for (int version = 0; version < 2; ++version) {
                const Json& s = version ? starts[i].second : starts[i].first;
                const int px = bx + version * (side + between);
                c.text(px, by + 14, "P" + std::to_string(whole(s, "player")) + (version ? " AFTER " : " BEFORE ") + std::to_string(whole(s, "common")) + "/" + std::to_string(whole(s, "resources")) + " IN ONE REGION",
                       version ? kRepairMint : kRepairDim, 2);
                picture(c, px, by + 34, basePanel(version ? after : before, version ? regionsAfter : regionsBefore, s, *found.get("edits"), side));
            }
        }
        return c.img;
    }
    // The whole repaired map with a number at each edited tile, and the tiles' places under it.
    static Image editsPicture(Editor& after, const Json& found) {
        const int edge = 24, head = 74, extent = 900;
        const double zoom = std::min(double(extent) / (after.width() * 32), double(extent) / (after.height() * 32));
        RenderOptions o;
        o.right = after.width() * 32.0, o.bottom = after.height() * 32.0, o.zoom = zoom;
        Canvas map{render(after, o)};
        const double tile = 32 * zoom;
        const auto color = [](const Json& e) { return e.str("kind") == "covered" ? kRepairGold : kRepairCoral; };
        for (const Json& s : found.get("before")->get("starts")->items) {  // (the ring that a new block needs a resource in)
            const double x = whole(s, "x") * zoom, y = whole(s, "y") * zoom;
            for (int d = 0; d < 360; ++d)
                if (d % 6 < 3) disc(map, x + 15 * tile * std::cos(d * 0.0174533), y + 15 * tile * std::sin(d * 0.0174533), 0.6, kRepairBlue);
            disc(map, x, y, 3, kRepairBlue);
        }
        const Json& edits = *found.get("edits");
        std::vector<std::pair<double, double>> marks, labels;
        for (const Json& e : edits.items) marks.push_back({(whole(e, "x") + 0.5) * tile, (whole(e, "y") + 0.5) * tile});
        for (const auto& [mx, my] : marks) {  // (each number at a free place near its tile)
            std::pair<double, double> best{std::clamp(mx, 16.0, map.img.width - 17.0), std::clamp(my, 16.0, map.img.height - 17.0)};
            double score = -1;
            for (const double radius : {31.0, 45.0, 59.0, 76.0, 97.0, 124.0})
                for (int k = 0; k < 16 && score < 26; ++k) {
                    const double x = mx + radius * std::cos(k * 0.3926991), y = my + radius * std::sin(k * 0.3926991);
                    if (x < 16 || y < 16 || x >= map.img.width - 16 || y >= map.img.height - 16) continue;
                    double nearest = 26;
                    for (const auto& [ox, oy] : labels) nearest = std::min(nearest, std::hypot(x - ox, y - oy));
                    for (const auto& [ox, oy] : marks) nearest = std::min(nearest, std::hypot(x - ox, y - oy) * 26 / 17);
                    if (nearest > score) score = nearest, best = {x, y};
                }
            labels.push_back(best);
        }
        for (size_t i = 0; i < marks.size(); ++i) line(map, marks[i].first, marks[i].second, labels[i].first, labels[i].second, color(edits.items[i]), 2);
        for (size_t i = 0; i < marks.size(); ++i) {
            const std::string n = std::to_string(i + 1);
            disc(map, marks[i].first, marks[i].second, 4, color(edits.items[i]));
            disc(map, labels[i].first, labels[i].second, 13, color(edits.items[i]));
            disc(map, labels[i].first, labels[i].second, 11, 0x101819);
            map.text(int(labels[i].first) - int(n.size()) * 4 + 1, int(labels[i].second) - 5, n, color(edits.items[i]), 2);
        }
        const int cols = 7, rows = std::max(1, (int(edits.items.size()) + cols - 1) / cols);
        Canvas c = repairCanvas(extent + 2 * edge, head + map.img.height + 24 + rows * 20 + 12);
        c.text(edge, 18, "EDITED TILE LOCATIONS", kRepairWhite, 4);
        int x = edge;
        for (const auto& [name, rgb] : {std::pair("15-TILE SPAWN RING", kRepairBlue), std::pair("COVERED EDIT", kRepairGold), std::pair("EXPOSED EDIT", kRepairCoral)}) {
            c.text(x, 52, name, rgb, 2);
            x += int(std::strlen(name)) * 8 + 24;
        }
        picture(c, edge + (extent - map.img.width) / 2, head, map.img);
        const int under = head + map.img.height + 20;
        if (edits.items.empty()) c.text(edge, under, "NO TERRAIN EDITS", kRepairDim, 2);
        for (size_t i = 0; i < edits.items.size(); ++i)
            c.text(edge + int(i % size_t(cols)) * (extent / cols), under + int(i / size_t(cols)) * 20,
                   std::to_string(i + 1) + ": " + std::to_string(whole(edits.items[i], "x")) + "," + std::to_string(whole(edits.items[i], "y")), color(edits.items[i]), 2);
        return c.img;
    }

    McpReply repair(const Json& a) {
        const fs::path source = upath(a.str("map")), out = upath(a.str("out"));
        const std::string kind = lower(ustr(source.extension()));
        std::error_code ec;
        if ((kind != ".scx" && kind != ".scm") || !fs::is_regular_file(source, ec)) fail("Choose a saved .scm or .scx map.");
        if (fs::exists(fs::symlink_status(out, ec))) fail("Choose a new repair output folder.");
        fs::create_directories(out.parent_path(), ec);
        const TempFolder temp(out.parent_path(), ".stardraft-pathing-");
        const fs::path original = temp.path / ("Original" + kind), saved = temp.path / "handoff", options = temp.path / "options.json", answerFile = temp.path / "answer.json";
        fs::copy_file(source, original, ec);
        if (ec) fail("cannot read " + ustr(source));
        fs::create_directory(saved);
        Obj given;
        for (const char* k : {"exposed_areas", "protected_areas"})
            if (const Json* v = a.get(k)) given.add(k, *v);
        const std::string text = jsonText(given);
        writeBytes(options, Bytes(text.begin(), text.end()));
        Json parts = jarr();
        parts.items = {jstr("distances"), jstr("pathing")};
        const Json before = step("map_get", Obj().add("map", ustr(original)).add("parts", parts));
        // The search in a program of its own: it can take long, and stops then.
        std::vector<std::string> words{ustr(mcp::ownProgram()), "pathing-repair"};
        if (!install_.empty()) words.push_back("--install=" + install_);
        words.insert(words.end(), {"--", ustr(original), ustr(saved), ustr(options)});
        const std::unique_ptr<mcp::Child> search = mcp::Child::start(words, workspace_, {}, answerFile);
        if (!search) fail("The repair search did not start.");
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(240);
        while (search->running()) {
            if (std::chrono::steady_clock::now() > until) {
                search->kill();
                fail("The bounded repair search exceeded 240 seconds. Try smaller reviewed areas.");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        const Json found = parseJson(readText(answerFile), "the repair search's result");
        if (!found.boolean("ok", false)) fail(found.str("error", "StarDraft could not search the map"));
        const fs::path repaired = saved / ("Repaired" + kind);
        const Json check = step("map_check", Obj().add("map", ustr(repaired)));
        if (!check.boolean("passed", false)) fail("The repaired copy did not pass StarDraft validation: " + (check.get("problems") ? jsonText(*check.get("problems")) : std::string()));
        const Json after = step("map_get", Obj().add("map", ustr(repaired)).add("parts", parts));
        if (jsonText(*before.get("distances")) != jsonText(*after.get("distances")))
            fail("The selected patch changes StarDraft ground distances or base reachability. Refine the reviewed areas.");
        const Json &was = *before.get("pathing"), &is = *after.get("pathing");
        if (was.integer("more", 0) || is.integer("more", 0)) fail("StarDraft truncated the pathing problem list, so new problems cannot be checked.");
        std::multiset<std::string> known;
        for (const Json& p : was.get("problems")->items) known.insert(jsonText(p));
        for (const Json& p : is.get("problems")->items) {
            const auto it = known.find(jsonText(p));
            if (it == known.end()) fail("The selected patch introduces new pathing problems. Refine the reviewed areas.");
            known.erase(it);
        }

        const char *const startsName = "Starting-base pathfinding.png", *const editsName = "Edited tile locations.png";
        McpReply r;
        {
            Editor first(s_.data), second(s_.data);  // (the steps above opened the game data)
            std::string err;
            if (!first.open(original, err) || !second.open(repaired, err)) fail(err);
            const Image starts = startsPicture(first, second, readBytes(saved / "before-regions.dat"), readBytes(saved / "after-regions.dat"), found), edits = editsPicture(second, found);
            if (!writePng(saved / startsName, starts) || !writePng(saved / editsName, edits)) fail("cannot write the pictures");
            r.images = {readBytes(saved / startsName), readBytes(saved / editsName)};
        }
        fs::remove(saved / "before-regions.dat", ec), fs::remove(saved / "after-regions.dat", ec);
        Json rows = jarr();
        bool all = true;
        const Json &a0 = *found.get("before")->get("starts"), &b0 = *found.get("after")->get("starts");
        for (size_t i = 0; i < a0.items.size() && i < b0.items.size(); ++i) {
            const Json &p = a0.items[i], &q = b0.items[i];
            all = all && whole(q, "common") == whole(p, "resources");
            rows.items.push_back(Obj().add("player", whole(p, "player")).add("resources", whole(p, "resources")).add("paired_before", whole(p, "paired"))
                                     .add("paired_after", whole(q, "paired")).add("common_before", whole(p, "common")).add("common_after", whole(q, "common")));
        }
        Obj verification;
        verification.add("profile", "SCV and Command Center").add("modeled_mining", rows).add("all_starts_in_one_region", all)
            .add("regions_before", was.get("regions") ? *was.get("regions") : Json{}).add("regions_after", is.get("regions") ? *is.get("regions") : Json{})
            .add("ground_distances_match", true).add("new_pathing_problems", 0).add("map_check_passed", true).add("in_game_mining_checked", false);
        const std::string checks = jsonText(verification) + "\n";
        writeBytes(saved / "Verification.json", Bytes(checks.begin(), checks.end()));
        // (a new folder: one that came there meanwhile stays as it is)
        if (!fs::create_directory(out, ec) || ec) fail("Choose a new repair output folder.");
        std::vector<fs::path> placed;
        for (const auto& file : fs::directory_iterator(saved)) {
            fs::rename(file.path(), out / file.path().filename(), ec);
            if (ec) {
                std::error_code ignored;
                for (const fs::path& p : placed) fs::remove(p, ignored);
                fs::remove(out, ignored);
                fail("cannot write in " + ustr(out));
            }
            placed.push_back(out / file.path().filename());
        }
        Json files = jarr();
        files.items = {jstr(ustr(out / startsName)), jstr(ustr(out / editsName))};
        verification.add("map", ustr(out / repaired.filename())).add("plan", ustr(out / "Pathing repair.plan")).add("verification", ustr(out / "Verification.json")).add("images", files);
        for (const char* k : {"edits", "pruned_tiles", "candidates_per_start"})
            if (const Json* v = found.get(k)) verification.add(k, *v);
        r.result = answer(verification);
        return r;
    }
