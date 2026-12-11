// stardraft-cli: dynamic triggers (include/stardraft/dynamic_triggers.h); included by main.cpp after triggers.inc.
//
//   dynamic-compile <map> <source.l> --out <new map> [--text] [--runner-only]
//
// Compiles a LangUMS program against a classic map and writes the map with the generated triggers after its classic
// triggers. The map keeps the fingerprint of the output and the source (stardraft\dynamic-triggers.txt and .l), so the
// next dynamic-compile of the new map replaces the output. --text: the generated triggers as classic trigger text.
// --runner-only: no direct handlers (all through LangUMS's program runner). Refused: an EUD project's map, a protected
// map. No game data is needed.

namespace {

// The length of a WAV file in milliseconds (its "fmt " byte rate and its "data" size); 0 when it does not read.
uint32_t wavMilliseconds(const Bytes& b) {
    auto u32 = [&](size_t at) {
        uint32_t v = 0;
        if (at + 4 <= b.size()) std::memcpy(&v, b.data() + at, 4);
        return v;
    };
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0) return 0;
    uint32_t byteRate = 0, dataSize = 0;
    for (size_t at = 12; at + 8 <= b.size();) {
        const uint32_t size = u32(at + 4);
        if (std::memcmp(b.data() + at, "fmt ", 4) == 0) byteRate = u32(at + 16);
        if (std::memcmp(b.data() + at, "data", 4) == 0) dataSize = size;
        at += 8 + size + (size & 1);
    }
    return byteRate ? uint32_t(uint64_t(dataSize) * 1000 / byteRate) : 0;
}

// The game's unit names for the trigger text, when the game data opens (else none: LangUMS's names).
std::function<std::string(uint32_t)> gameUnitNames(Session& s, std::shared_ptr<UnitTypes>& keep) {
    try {
        if (!s.dataOpen) {
            openGameData(s.data, s.args.get("install"));
            s.dataOpen = true;
        }
        auto types = std::make_shared<UnitTypes>();
        std::string err;
        if (!types->load(s.data, err)) return {};
        keep = types;
        return [types](uint32_t v) { return v < types->size() ? (*types)[uint16_t(v)].name : std::string(); };
    } catch (const std::exception&) {
        return {};
    }
}

Json cmdDynamicCompile(Session& s) {
    if (s.args.positional.size() < 2 || !s.args.has("out"))
        fail("usage: stardraft-cli dynamic-compile <map> <source.l> --out <new map> [--text] [--runner-only]");
    const fs::path map = fs::absolute(upath(s.args.positional[0])), source = upath(s.args.positional[1]);
    const fs::path out = fs::absolute(upath(s.args.get("out")));
    if (dynamicTriggersEudProjectMap(map)) fail("dynamic triggers are for classic maps; " + ustr(map) + " is an EUD project's map");
    Bytes raw;
    std::vector<ArchiveFile> files;
    std::string err;
    bool otherLocale = false;
    if (isChk(map)) {
        raw = readBytes(map);
    } else {
        if (!readMapChk(map, raw, err, &otherLocale)) fail(err);
        std::vector<ArchiveFile> all;
        if (!readMapFiles(map, all, err)) fail(err);
        for (ArchiveFile& f : all)
            if (lower(f.name) != lower(kChkArchivePath)) files.push_back(std::move(f));
    }
    ParseReport report;
    Chk chk = Chk::parse(raw, &report);
    const std::string protection = mapProtection(chk, report, otherLocale);
    if (!protection.empty()) fail("The map is protected: stardraft-cli does not read or change it (" + protection + ")");

    DynamicTriggerOutput previous;
    bool hasPrevious = false;
    for (const ArchiveFile& f : files)
        if (lower(f.name) == lower(kDynamicTriggersFile))
            hasPrevious = DynamicTriggerOutput::parse(std::string(f.data.begin(), f.data.end()), previous);
    DynamicTriggerOptions options;
    options.direct = !s.args.has("runner-only");
    options.soundLength = [&files](const std::string& name) {
        const std::string want = lower("staredit\\wav\\" + name);
        for (const ArchiveFile& f : files)
            if (lower(f.name) == want) return wavMilliseconds(f.data);
        return 0u;
    };
    const std::string text = readText(source);
    DynamicTriggerResult r;
    DynamicTriggerError e;
    if (!compileDynamicTriggers(chk, text, hasPrevious ? &previous : nullptr, options, r, e))
        fail(e.line ? "line " + std::to_string(e.line) + ", column " + std::to_string(e.column) + ": " + e.message : e.message);

    // The fingerprint and the source go with the map (an archive; a .chk keeps only the triggers).
    std::erase_if(files, [](const ArchiveFile& f) { return lower(f.name) == lower(kDynamicTriggersFile) || lower(f.name) == lower(kDynamicTriggersSourceFile); });
    const std::string print = r.output.text();
    files.push_back({kDynamicTriggersFile, Bytes(print.begin(), print.end())});
    files.push_back({kDynamicTriggersSourceFile, Bytes(text.begin(), text.end())});
    if (isChk(out)) {
        writeBytes(out, chk.serialize());
        r.warnings.push_back("a .chk has no room for the source and the fingerprint: the next compile cannot replace this output");
    } else if (!writeMap(out, chk.serialize(), files, err)) {
        fail(err);
    }

    Obj o;
    Json switches = jarr(), deaths = jarr(), warnings = jarr();
    for (int sw : r.output.switches) switches.items.push_back(jnum(sw + 1));  // (1-256, as the editor shows them)
    for (const auto& d : r.output.deathCounters)
        deaths.items.push_back(Obj().add("player", d.first + 1).add("unit", d.second));
    for (const std::string& w : r.warnings) warnings.items.push_back(jstr(w));
    o.add("map", ustr(map)).add("out", ustr(out)).add("replaced", hasPrevious && previous.count > 0)
        .add("classic_triggers", r.classicTriggers).add("triggers", double(r.output.count))
        .add("direct_handlers", r.directHandlers).add("direct_triggers", r.directTriggers).add("runner_triggers", r.runnerTriggers)
        .add("switches", switches).add("death_counters", deaths).add("strings", double(r.output.strings.size()))
        .add("warnings", warnings);
    if (s.args.has("text")) {
        std::shared_ptr<UnitTypes> types;
        o.add("text", dynamicTriggersText(chk, r.output.first, r.output.count, gameUnitNames(s, types)));
    }
    return o;
}

// dynamic-text <map> [--all]: the map's generated triggers (by its fingerprint) as classic trigger text; --all: every
// trigger of the map.
Json cmdDynamicText(Session& s) {
    const fs::path map = fs::absolute(upath(s.args.positional.at(0)));
    Bytes raw, print;
    std::string err;
    if (isChk(map)) raw = readBytes(map);
    else if (!readMapChk(map, raw, err)) fail(err);
    const Chk chk = Chk::parse(raw);
    DynamicTriggerOutput o;
    const bool has = !isChk(map) && readMapFile(map, print, err, kDynamicTriggersFile) &&
                     DynamicTriggerOutput::parse(std::string(print.begin(), print.end()), o);
    const size_t all = readClassicTriggers(chk).triggers.size();
    if (!has && !s.args.has("all")) fail("the map has no dynamic triggers (no " + std::string(kDynamicTriggersFile) + "); --all shows every trigger");
    std::shared_ptr<UnitTypes> types;
    const size_t first = s.args.has("all") ? 0 : o.first, count = s.args.has("all") ? all : o.count;
    return Obj().add("map", ustr(map)).add("first", double(first + 1)).add("triggers", double(count))
        .add("text", dynamicTriggersText(chk, first, count, gameUnitNames(s, types)));
}

}  // namespace
