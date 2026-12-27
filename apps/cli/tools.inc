// stardraft-cli: the pathing check, the campaigns and the search in the classic triggers, as JSON (included by main.cpp
// after map_more.inc; it uses main.cpp's helpers).
//
//   get <map> pathing                      the nooks and crannies of the ground (Scenario > Check pathing)
//   get <map> distances                    the ground distances between the start locations and the bases
//   get <map> walk                         the walkable ground and its level, one character per minitile
//   get <map> triggers --find <text>       the classic triggers that have the text in a condition or an action
//   campaign-new <folder> <name> [--source <folder>] [--output <folder>]
//                                          a campaign (campaign.json in the folder), with its source and output folders
//   campaign <folder>                      its name, folders, maps and decisions, and how the maps go to each other
//                                          ("flow": what each map sets and reads, its copies, and the links with the
//                                          values that take them)
//   campaign-apply <folder> <ops>          add_map (file), move_map (map, to: its new place from 1), remove_map (map),
//                                          rename_map (map, name), set_name (name), set_output (folder), set_target
//                                          (target: "remastered" or "classic"), add_decision (name, map, outcomes:
//                                          [names]), edit_decision (name, to, outcomes, counter: {unit, player}),
//                                          remove_decision (name), link_map and unlink_map (map, to; link_map: decision
//                                          and value, a name, for a branch), new_map (after, name, copy: true or parts),
//                                          copy_parts (from, to: [maps], parts: "settings", "unit_names", "title",
//                                          "players", "switches", "locations", "terrain"),
//                                          place_map (map, after, before: between two maps, with its next maps); saved
//                                          when all of them work (rename_map, remove_decision, link_map, unlink_map,
//                                          new_map, copy_parts and place_map change the map files at once)
//   campaign-build <folder> [--map <file> --outcomes <A,B>] [--check]
//                                          the maps into the output folder for the target (docs/dev/campaign-outcomes.md);
//                                          with --map, only that map's copy for the outcomes (one letter for each decision
//                                          it carries); --check: only the checks, no file written. A check that stops the
//                                          build gives "built": false and its "errors"

const char* pathingKindName(PathingProblemKind k) {
    switch (k) {
    case PathingProblemKind::TooManyRegions: return "too_many_regions";
    case PathingProblemKind::Pocket: return "pocket";
    case PathingProblemKind::Gap: return "gap";
    case PathingProblemKind::SmallUnitsOnly: return "small_units_only";
    case PathingProblemKind::ClosedPassage: return "closed_passage";
    case PathingProblemKind::SmallRegion: return "small_region";
    }
    return "unknown";
}

// The pathing check of the map: its regions, its problems (a box in minitiles' map pixels, and the fix of a pocket when
// it has one) and the count of each kind.
Json pathingJson(const Editor& ed) {
    const PathingRegions regions = computePathingRegions(ed.terrain(), ed.tileset());
    const PathingCheck c = checkPathing(regions, ed.terrain(), ed.tileset(), ed.units());
    Json a = jarr();
    for (const PathingProblem& p : c.problems) {
        Obj o;
        o.add("kind", pathingKindName(p.kind)).add("x", p.x).add("y", p.y).add("box", jrect(p.x0, p.y0, p.x1, p.y1));
        if (p.fixTileX >= 0) o.add("fix", Obj().add("tile_x", p.fixTileX).add("tile_y", p.fixTileY));
        a.items.push_back(o);
    }
    return Obj()
        .add("regions", int(regions.regions.size()))
        .add("connected_areas", int(regions.groups))
        .add("problems", a)
        .add("more", double(c.more))
        .add("pockets", c.pockets)
        .add("gaps", c.gaps)
        .add("small_units_only", c.narrow)
        .add("closed", c.closed)
        .add("small_regions", c.smallRegions);
}

// --- Distances ------------------------------------------------------------------------------------------------------

constexpr uint16_t kStartLocationType = 214, kGeyserType = 188;
bool isMineralField(uint16_t t) { return t >= 176 && t <= 178; }

// The bases: the mineral fields and geysers that are less than 320 px from each other, each group with its center.
struct ResourceBase {
    int x = 0, y = 0, minerals = 0, geysers = 0;
    double resources = 0;
};
std::vector<ResourceBase> resourceBases(const Editor& ed) {
    std::vector<const Unit*> res;
    for (const Unit& u : ed.units())
        if (isMineralField(u.type) || u.type == kGeyserType) res.push_back(&u);
    std::vector<int> group(res.size(), -1);
    int groups = 0;
    for (size_t i = 0; i < res.size(); ++i) {
        if (group[i] >= 0) continue;
        group[i] = groups;
        std::vector<size_t> todo{i};
        while (!todo.empty()) {
            const size_t k = todo.back();
            todo.pop_back();
            for (size_t j = 0; j < res.size(); ++j)
                if (group[j] < 0 && std::hypot(double(res[j]->x) - res[k]->x, double(res[j]->y) - res[k]->y) < 320) group[j] = groups, todo.push_back(j);
        }
        ++groups;
    }
    std::vector<ResourceBase> bases(static_cast<size_t>(groups));
    std::vector<int> count(size_t(groups), 0);
    for (size_t i = 0; i < res.size(); ++i) {
        ResourceBase& b = bases[size_t(group[i])];
        b.x += res[i]->x, b.y += res[i]->y, ++count[size_t(group[i])];
        (isMineralField(res[i]->type) ? b.minerals : b.geysers)++;
        b.resources += res[i]->resources;
    }
    for (size_t g = 0; g < bases.size(); ++g) bases[g].x /= count[g], bases[g].y /= count[g];
    return bases;
}

// The ground distance (px, along walkable minitiles: 8-way, a diagonal step only past two walkable sides) from (x, y)
// to each minitile, -1 where the ground does not reach. The start is the walkable minitile nearest (x, y), within 64 px.
std::vector<float> groundDistances(const PathingRegions& p, int x, int y) {
    const int w = p.walkW(), h = p.walkH();
    std::vector<float> dist(size_t(w) * h, -1.f);
    int sx = -1, sy = -1;
    for (int r = 0; r <= 8 && sx < 0; ++r)
        for (int dy = -r; dy <= r && sx < 0; ++dy)
            for (int dx = -r; dx <= r; ++dx)
                if (std::max(std::abs(dx), std::abs(dy)) == r && p.walkable(x / 8 + dx, y / 8 + dy)) {
                    sx = x / 8 + dx, sy = y / 8 + dy;
                    break;
                }
    if (sx < 0) return dist;
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q;
    dist[size_t(sy) * w + sx] = 0;
    q.push({0.f, sy * w + sx});
    while (!q.empty()) {
        const auto [d, at] = q.top();
        q.pop();
        if (d > dist[size_t(at)]) continue;
        const int ax = at % w, ay = at / w;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                const int nx = ax + dx, ny = ay + dy;
                if (!p.walkable(nx, ny) || (dx && dy && (!p.walkable(ax + dx, ay) || !p.walkable(ax, ay + dy)))) continue;
                const float nd = d + (dx && dy ? 11.31f : 8.f);
                float& old = dist[size_t(ny) * w + nx];
                if (old < 0 || nd < old) old = nd, q.push({nd, ny * w + nx});
            }
    }
    return dist;
}

// The distance at (x, y): the nearest minitile within 64 px that the ground reaches, or -1.
double distanceAt(const std::vector<float>& dist, const PathingRegions& p, int x, int y) {
    double best = -1;
    for (int dy = -8; dy <= 8; ++dy)
        for (int dx = -8; dx <= 8; ++dx) {
            const int mx = x / 8 + dx, my = y / 8 + dy;
            if (mx < 0 || my < 0 || mx >= p.walkW() || my >= p.walkH()) continue;
            const float d = dist[size_t(my) * p.walkW() + mx];
            if (d >= 0 && (best < 0 || d + std::hypot(dx, dy) * 8 < best)) best = d + std::hypot(dx, dy) * 8;
        }
    return best;
}

// get <map> distances: the start locations, the bases (resource groups) and, from each start location, the ground
// distance in px to each other start location and to each base (null: the ground does not reach it). Units and
// buildings are not obstacles; doodads and terrain are.
Json distancesJson(const Editor& ed) {
    const PathingRegions regions = computePathingRegions(ed.terrain(), ed.tileset());
    std::vector<const Unit*> starts;
    for (const Unit& u : ed.units())
        if (u.type == kStartLocationType && u.owner < 8) starts.push_back(&u);
    std::sort(starts.begin(), starts.end(), [](const Unit* a, const Unit* b) { return a->owner < b->owner; });
    const std::vector<ResourceBase> bases = resourceBases(ed);
    auto jdist = [](double d) { return d < 0 ? Json() : jnum(double(std::lround(d))); };
    Json js = jarr(), jb = jarr();
    for (size_t i = 0; i < bases.size(); ++i)
        jb.items.push_back(Obj().add("base", int(i + 1)).add("x", bases[i].x).add("y", bases[i].y).add("minerals", bases[i].minerals)
            .add("geysers", bases[i].geysers).add("resources", bases[i].resources));
    for (const Unit* s : starts) {
        const std::vector<float> dist = groundDistances(regions, s->x, s->y);
        Json toStarts = jarr(), toBases = jarr();
        for (const Unit* o : starts)
            if (o != s) toStarts.items.push_back(Obj().add("player", o->owner + 1).add("distance", jdist(distanceAt(dist, regions, o->x, o->y))));
        for (size_t i = 0; i < bases.size(); ++i)
            toBases.items.push_back(Obj().add("base", int(i + 1)).add("distance", jdist(distanceAt(dist, regions, bases[i].x, bases[i].y))));
        js.items.push_back(Obj().add("player", s->owner + 1).add("x", s->x).add("y", s->y).add("to_start_locations", toStarts).add("to_bases", toBases));
    }
    return Obj().add("bases", jb).add("start_locations", js);
}

// get <map> walk: one row of text per minitile row (8 px), one character per minitile: 0, 1, 2 walkable low, middle
// or high ground; # not walkable; x walkable ground under a building or a resource (a static obstacle).
Json walkJson(const Editor& ed) {
    const PathingInput in{&ed.terrain(), &ed.tileset(), &ed.unitTypes(), &ed.units(), &ed.sprites()};
    const WalkGrid g = buildWalkGrid(in);
    Json rows = jarr();
    for (int y = 0; y < g.height; ++y) {
        std::string row(size_t(g.width), '#');
        for (int x = 0; x < g.width; ++x) {
            const uint8_t c = g.cells[size_t(y) * g.width + x];
            if (c & WalkGrid::kTerrainWalkable) row[size_t(x)] = (c & WalkGrid::kBlocked) ? 'x' : char('0' + g.elevation(x, y));
        }
        rows.items.push_back(jstr(row));
    }
    return Obj().add("cell", 8).add("width", g.width).add("height", g.height).add("rows", rows);
}

// The classic triggers whose JSON has the text (any case). Each keeps its index, so it can be named in an op.
Json filterTriggers(const Json& all, const std::string& text) {
    const std::string want = lower(text);
    Json a = jarr();
    for (const Json& t : all.items)
        if (lower(jsonText(t)).find(want) != std::string::npos) a.items.push_back(t);
    return a;
}

// --- Campaigns (campaign.h) ------------------------------------------------------------------------------------------

Json campaignJson(const Campaign& c) {
    Json maps = jarr();
    for (size_t i = 0; i < c.maps.size(); ++i) maps.items.push_back(Obj().add("map", int(i + 1)).add("file", ustr(c.mapFile(i))));
    Json decisions = jarr();
    for (const CampaignDecision& d : c.decisions) {
        Json outcomes = jarr();
        for (size_t i = 0; i < d.outcomes.size(); ++i)
            outcomes.items.push_back(Obj().add("letter", std::string(1, campaignOutcomeLetter(int(i)))).add("name", d.outcomes[i]).add("value", int(i + 1)));
        decisions.items.push_back(Obj().add("name", d.name).add("map", ustr(d.map)).add("outcomes", outcomes)
                                      .add("counter", Obj().add("unit", int(d.unit)).add("player", int(d.player) + 1)));
    }
    return Obj().add("folder", ustr(c.folder)).add("name", c.name).add("target", std::string(campaignTargetKey(c.target)))
        .add("source", ustr(c.sourceFolder())).add("output", ustr(c.outputFolder()))
        .add("maps", maps).add("decisions", decisions);
}

// How the maps go to each other (campaignFlow), with the maps by their number from 1 and the values by name.
Json campaignFlowJson(const Campaign& c) {
    const CampaignFlow flow = campaignFlow(c);
    const auto names = [&](const std::vector<int>& ds) {
        Json a = jarr();
        for (int d : ds) a.items.push_back(jstr(c.decisions[size_t(d)].name));
        return a;
    };
    const auto valuesOf = [&](const CampaignLink& l) {
        Json o = Obj();
        for (size_t d = 0; d < l.values.size(); ++d) {
            if (l.values[d].empty()) continue;
            Json a = jarr();
            for (int v : l.values[d]) a.items.push_back(jstr(c.decisions[d].outcomes[size_t(v)]));
            o = Obj(o).add(c.decisions[d].name, a);
        }
        return o;
    };
    Json maps = jarr(), links = jarr(), copies = jarr(), copyLinks = jarr();
    for (size_t k = 0; k < flow.maps.size(); ++k) {
        const CampaignFlowMap& m = flow.maps[k];
        Obj o = Obj().add("map", int(k + 1)).add("title", m.title).add("width", m.width).add("height", m.height).add("sets", names(m.sets))
                    .add("reads", names(m.reads)).add("carries", names(m.carries)).add("copies", m.copies);
        if (!m.error.empty()) o.add("error", m.error);
        maps.items.push_back(o);
    }
    for (const CampaignLink& l : flow.links) links.items.push_back(Obj().add("from", l.from + 1).add("to", l.to + 1).add("values", valuesOf(l)));
    for (const CampaignVariant& v : flow.copies) copies.items.push_back(jstr(campaignVariantName(c, v)));
    for (const CampaignLink& l : flow.copyLinks)
        copyLinks.items.push_back(Obj().add("from", campaignVariantName(c, flow.copies[size_t(l.from)])).add("to", campaignVariantName(c, flow.copies[size_t(l.to)])));
    Obj out = Obj().add("maps", maps).add("links", links).add("copies", copies).add("copy_links", copyLinks);
    if (!flow.error.empty()) out.add("error", flow.error);
    return out;
}

Json cmdCampaignNew(const Args& args) {
    if (args.positional.size() < 2) fail("usage: stardraft-cli campaign-new <folder> <name> [--source <folder>] [--output <folder>]");
    Campaign c;
    std::string err;
    if (!c.create(upath(args.positional[0]), args.positional[1], err, upath(args.get("source", "source")), upath(args.get("output", "output"))))
        fail(err);
    return campaignJson(c);
}


Json cmdCampaign(const Args& args) {
    if (args.positional.empty()) fail("campaign needs a folder (stardraft-cli help)");
    Campaign c;
    std::string err;
    if (!c.load(upath(args.positional[0]), err)) fail(err);
    return Obj(campaignJson(c)).add("flow", campaignFlowJson(c));
}

// The ops that change the maps themselves: link_map, unlink_map, new_map and copy_parts. Each writes its map files at once.
void campaignMapOp(const GameData& data, Campaign& c, const std::string& name, const Json& op) {
    const auto mapOf = [&](const std::string& text) {
        fs::path map = upath(text);
        if (c.mapIndex(map) < 0) map = fs::absolute(map);
        const int i = c.mapIndex(map);
        if (i < 0) fail("the map \"" + text + "\" is not in the campaign");
        return i;
    };
    const auto open = [&](Editor& ed, int i) {
        std::string e;
        if (!ed.open(c.mapFile(size_t(i)), e)) fail(e);
    };
    const auto save = [&](Editor& ed, int i) {
        std::string e;
        if (!ed.save(c.mapFile(size_t(i)), e)) fail(e);
    };
    CampaignParts parts;
    if (const Json* p = op.get("parts"); p && p->type == Json::Type::Array)
        for (const Json& v : p->items)
            if (!campaignPartFromName(v.s, parts)) fail("no part \"" + v.s + "\": settings, unit_names, title, players, switches, locations, terrain");
    std::string e;
    if (name == "place_map") {
        const int map = mapOf(op.str("map")), to = op.str("before").empty() ? -1 : mapOf(op.str("before"));
        const int from = !op.str("after").empty() ? mapOf(op.str("after")) : to >= 0 ? kCampaignAllBefore : -1;
        CampaignMove plan;
        if (!planCampaignMove(c, campaignFlow(c), map, from, to, plan, e)) fail(e);
        std::vector<std::unique_ptr<Editor>> maps;  // (each change is good before a file is written)
        for (const CampaignMoveStep& step : plan.steps) {
            open(*maps.emplace_back(std::make_unique<Editor>(data)), step.map);
            if (!applyCampaignMoveStep(*maps.back(), c, step, e)) fail(e);
        }
        for (size_t k = 0; k < maps.size(); ++k) save(*maps[k], plan.steps[k].map);
        return placeCampaignMap(c, map, plan.place);
    }
    if (name == "copy_parts") {
        if (!parts.any()) fail("missing \"parts\"");
        const int from = mapOf(op.str("from"));
        std::vector<int> to;
        if (const Json* t = op.get("to"); t && t->type == Json::Type::Array)
            for (const Json& v : t->items) to.push_back(mapOf(v.s));
        else to.push_back(mapOf(op.str("to")));
        Editor source(data);
        open(source, from);
        for (int i : to) {
            Editor ed(data);
            open(ed, i);
            if (!copyCampaignParts(ed, source, parts, e)) fail(e);
            save(ed, i);
        }
        return;
    }
    if (name == "new_map") {
        const int after = mapOf(op.str("after"));
        Editor like(data);
        open(like, after);
        std::vector<int> next;
        for (const CampaignLink& l : campaignFlow(c).links)
            if (l.from == after) next.push_back(l.to);
        const std::string file = op.str("name").empty() ? campaignNextName(c, after) : op.str("name");
        if (!newCampaignMap(c, data, like, after, file, op.boolean("copy", false), parts, campaignPlaceAfter(after, next), e)) fail(e);
        return;
    }
    const int from = mapOf(op.str("map")), to = mapOf(op.str("to"));
    Editor ed(data);
    open(ed, from);
    if (name == "unlink_map") {
        if (!unlinkCampaignMap(ed, c, from, to)) fail("the map does not go there");
        return save(ed, from);
    }
    int decision = -1, value = -1;
    if (const std::string n = op.str("decision"); !n.empty()) {
        for (size_t d = 0; d < c.decisions.size(); ++d)
            if (c.decisions[d].name == n) decision = int(d);
        if (decision < 0) fail("no scenario outcome \"" + n + "\"");
        const auto& values = c.decisions[size_t(decision)].outcomes;
        value = int(std::find(values.begin(), values.end(), op.str("value")) - values.begin());
        if (size_t(value) >= values.size()) fail("the scenario outcome \"" + n + "\" has no value \"" + op.str("value") + "\"");
    }
    bool made = false;
    if (!linkCampaignMap(ed, c, from, to, decision, value, made, e)) fail(e);
    save(ed, from);
}

// `game`: the game's files, opened when an op needs them.
Json cmdCampaignApply(const Args& args, const std::function<const GameData&()>& game) {
    if (args.positional.size() < 2) fail("usage: stardraft-cli campaign-apply <folder> <ops.json | '[...]'>");
    Campaign c;
    std::string err;
    if (!c.load(upath(args.positional[0]), err)) fail(err);
    const std::string src = args.positional[1];
    const bool inlineText = !src.empty() && (src[0] == '[' || src[0] == '{');
    if (src == "-") fail("campaign-apply takes its operations inline or from a file");
    const std::string text = inlineText ? src : readText(upath(src));
    const Json doc = parseJson(text, "the operations");
    const Json* ops = doc.type == Json::Type::Array ? &doc : doc.get("ops");
    if (!ops || ops->type != Json::Type::Array) fail("the operations must be a list, or an object with \"ops\": [...]");
    for (size_t i = 0; i < ops->items.size(); ++i) {
        const Json& op = ops->items[i];
        try {
            const std::string name = op.str("op");
            if (name == "add_map") {
                if (op.str("file").empty()) fail("missing \"file\"");
                // A relative path is relative to the working directory, as the command line gives it: the campaign keeps
                // the absolute one (and writes it relative to its folder when the map is inside it).
                const fs::path file = fs::absolute(upath(op.str("file")));
                std::error_code ec;
                if (!fs::is_regular_file(file, ec)) fail("no map file " + ustr(file));
                if (!c.add(file)) fail("the map is in the campaign already");
            } else if (name == "set_name") {
                c.name = textOf(op, "name");
            } else if (name == "set_target") {
                const std::string t = op.str("target");
                if (t != campaignTargetKey(CampaignTarget::Remastered) && t != campaignTargetKey(CampaignTarget::Classic))
                    fail("\"target\" must be \"remastered\" or \"classic\"");
                c.target = t == campaignTargetKey(CampaignTarget::Classic) ? CampaignTarget::Classic : CampaignTarget::Remastered;
            } else if (name == "set_output") {
                if (op.str("folder").empty()) fail("missing \"folder\"");
                c.output = upath(op.str("folder"));
            } else if (name == "add_decision") {
                std::vector<std::string> outcomes;
                if (const Json* o = op.get("outcomes"); o && o->type == Json::Type::Array)
                    for (const Json& v : o->items)
                        if (v.type == Json::Type::String) outcomes.push_back(v.s);
                fs::path map = upath(op.str("map"));
                if (c.mapIndex(map) < 0) map = fs::absolute(map);
                std::string e;
                if (!c.addDecision(op.str("name"), map, outcomes, e, campaignUsedUnits(c))) fail(e);
            } else if (name == "edit_decision" || name == "remove_decision") {
                const std::string n = op.str("name");
                const auto at = std::find_if(c.decisions.begin(), c.decisions.end(), [&](const CampaignDecision& d) { return d.name == n; });
                if (at == c.decisions.end()) fail("no scenario outcome \"" + n + "\"");
                const size_t which = size_t(at - c.decisions.begin());
                std::string e;
                std::vector<fs::path> changed;
                if (name == "remove_decision") {  // (its letter goes out of the next map rows)
                    if (!removeCampaignDecision(c, which, changed, e)) fail(e);
                    continue;
                }
                CampaignDecision to = *at;
                if (!op.str("to").empty()) to.name = op.str("to");
                if (const Json* o = op.get("outcomes"); o && o->type == Json::Type::Array) {
                    to.outcomes.clear();
                    for (const Json& v : o->items)
                        if (v.type == Json::Type::String) to.outcomes.push_back(v.s);
                }
                if (const Json* k = op.get("counter"); k && k->type == Json::Type::Object) {
                    const int unit = k->integer("unit", to.unit), player = k->integer("player", to.player + 1);
                    if (unit < 0 || unit > 227 || player < 1 || player > 12) fail("\"counter\" is a unit of 0 to 227 and a player of 1 to 12");
                    to.unit = uint16_t(unit), to.player = uint8_t(player - 1);
                }
                if (!c.editDecision(which, to, e)) fail(e);
            } else if (name == "link_map" || name == "unlink_map" || name == "new_map" || name == "copy_parts" || name == "place_map") {
                campaignMapOp(game(), c, name, op);
            } else if (name == "move_map" || name == "remove_map" || name == "rename_map") {
                fs::path map = upath(op.str("map"));
                if (c.mapIndex(map) < 0) map = fs::absolute(map);
                const int i = c.mapIndex(map);
                if (i < 0) fail("the map is not in the campaign");
                if (name == "rename_map") {
                    std::string e;
                    std::vector<fs::path> changed;
                    if (!renameCampaignMap(c, size_t(i), op.str("name"), changed, e)) fail(e);
                } else if (name == "remove_map") {  // (the file stays; the decisions that it sets go)
                    std::erase_if(c.decisions, [&](const CampaignDecision& d) { return c.mapIndex(d.map) == i; });
                    c.maps.erase(c.maps.begin() + i);
                } else {
                    const int to = op.integer("to", 0) - 1;
                    if (to < 0 || size_t(to) >= c.maps.size()) fail("\"to\" is the map's new place, 1 to " + std::to_string(c.maps.size()));
                    const fs::path moved = c.maps[size_t(i)];
                    c.maps.erase(c.maps.begin() + i);
                    c.maps.insert(c.maps.begin() + to, moved);
                }
            } else {
                fail("unknown campaign op \"" + name + "\": add_map, move_map, remove_map, rename_map, set_name, set_output, set_target, add_decision, edit_decision, remove_decision, link_map, unlink_map, new_map, copy_parts");
            }
        } catch (const std::exception& e) {
            fail("op " + std::to_string(i) + " (" + op.str("op", "?") + "): " + e.what() + "; the campaign is not changed");
        }
    }
    if (!c.save(err)) fail(err);
    return campaignJson(c);
}
