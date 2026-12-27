// The sounds of a mod (docs/spec/game-mods.md SCR-170 to SCR-174; stardraft/sfx_list.h): its rez\sfx.json, else the game's, as the table of the
// tab SFX data. The table's Sound File is a number into `files`, so Undo and the Table view work as in the other tabs.

struct ModSounds {
    fs::path folder;            // the mod (empty: no list is open)
    stardraft::SfxList list;    // as the mod opened
    std::string opened;         // its text
    std::string stored;         // the file's text now
    bool had = false, has = false;  // the mod had the file when it opened, and has it now
    std::vector<std::string> files;  // what Sound File can be: 0 None, the game's (sfxdata.tbl), then the others
    std::map<std::string, int> fileAt;  // by the name in lower case
    std::map<int, std::string> ids;     // of the new sounds, by number
};
ModSounds gModSounds;

const char* const kSfxList = "rez\\sfx.json";
bool modSoundsOn() { return dataState().mod && dataState().mod == activeGameMod() && !gModSounds.folder.empty(); }

std::string soundKey(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
int soundFileNumber(const std::string& file) {
    if (file.empty() || file == "(null)") return 0;
    ModSounds& m = gModSounds;
    const auto [it, fresh] = m.fileAt.try_emplace(soundKey(file), int(m.files.size()));
    if (fresh) {
        std::string name = file;
        std::replace(name.begin(), name.end(), '/', '\\');
        m.files.push_back(name);
    }
    return it->second;
}
std::vector<uint32_t> soundRow(const stardraft::SfxEntry& e, int file) {
    return {uint32_t(file), uint32_t(std::clamp(e.priority, 0, 255)), e.flags(), uint32_t(e.lengthAdjust) & 0xFFFF, uint32_t(std::clamp(e.minVolume, 0, 255))};
}
// The number of a sound's file: the game's own number for one that the mod did not change (two numbers can have the same file).
int soundFileOf(const DatTable& t, const stardraft::SfxEntry& e, int sound) {
    const DatField* f = t.field("Sound File");
    if (f && sound < DatSchema::find("sfxdata")->entries)
        if (const uint32_t game = t.stock(*f, sound); game < gModSounds.files.size() && soundKey(gModSounds.files[game]) == soundKey(e.file)) return int(game);
    return soundFileNumber(e.file);
}

bool dataSoundsLoad(const stardraft::GameMod& mod, DatTable& t, std::string& err) {
    gModSounds = {};
    ModSounds& m = gModSounds;
    const GameData& game = shellState().data;
    const stardraft::ModFolderFiles files(game, mod.folder());
    const std::string place = stardraft::campaignPlace(files, kSfxList);
    Bytes b;
    std::string why;
    if (!files.read(place, b, m.had, why)) return err = narrow(tr(L"Could not read the sound list: ")) + why, false;
    if (!m.list.read(b, why) || int(m.list.sounds().size()) < t.schema().entries) {
        if (why.empty()) why = "it has fewer sounds than the game";
        return err = narrow(tr(L"Could not read the sound list: ")) + why, false;
    }
    m.opened.assign(b.begin(), b.end()), m.has = m.had;
    if (m.had) m.stored = m.opened;
    m.files = {"None"};
    for (const std::string& s : files.strings("arr\\sfxdata.tbl")) m.fileAt.try_emplace(soundKey(s), int(m.files.size())), m.files.push_back(s);
    std::vector<std::vector<uint32_t>> rows;
    for (size_t i = 0; i < m.list.sounds().size(); ++i) rows.push_back(soundRow(m.list.sounds()[i], soundFileOf(t, m.list.sounds()[i], int(i))));
    if (!t.setRows(rows, m.files, err)) return false;
    m.folder = mod.folder();
    return true;
}

uint32_t soundValue(const DatTable& t, int field, int sound) { return t.value(t.schema().fields[size_t(field)], sound); }
std::vector<std::vector<uint32_t>> soundRows(const DatTable& t) {
    std::vector<std::vector<uint32_t>> rows(size_t(t.schema().entries));
    for (int e = 0; e < t.schema().entries; ++e)
        for (int k = 0; k < int(t.schema().fields.size()); ++k) rows[size_t(e)].push_back(soundValue(t, k, e));
    return rows;
}
// Bits of Flags that the list has no place for are off, and Sound File is one of the files.
void dataSoundsTidy(DatTable& t) {
    if (t.schema().name != "sfxdata" || !t.extended()) return;
    const DatField &file = t.schema().fields[0], &flags = t.schema().fields[2];
    for (int e = 0; e < t.schema().entries; ++e) {
        if (const uint32_t v = t.value(flags, e); v & ~stardraft::SfxEntry::kFlags) t.set(flags, e, v & stardraft::SfxEntry::kFlags);
        if (t.value(file, e) >= gModSounds.files.size()) t.set(file, e, 0);
    }
}
// The table into the mod's rez\sfx.json. With no change left, a file that a change made goes again.
bool dataSoundsSave(const DatTable& t, std::string& err) {
    ModSounds& m = gModSounds;
    if (m.folder.empty() || !dataState().mod || !samePath(dataState().mod->folder(), m.folder)) return err = "rez\\sfx.json did not load: not saved, so nothing in it is lost", false;
    const int old = int(m.list.sounds().size());
    std::vector<stardraft::SfxEntry> want = m.list.sounds();
    want.resize(size_t(t.schema().entries));
    std::erase_if(m.ids, [&](const auto& p) { return p.first >= t.schema().entries; });
    for (int e = 0; e < t.schema().entries; ++e) {
        stardraft::SfxEntry& s = want[size_t(e)];
        const uint32_t file = soundValue(t, 0, e);
        const auto was = e < old ? soundRow(s, file < m.files.size() && soundKey(m.files[file]) == soundKey(s.file.empty() || s.file == "(null)" ? "None" : s.file) ? int(file) : -1) : std::vector<uint32_t>(5, ~0u);
        if (file != was[0]) {
            s.file = file && file < m.files.size() ? m.files[file] : "(null)";
            std::replace(s.file.begin(), s.file.end(), '\\', '/');
        }
        if (const uint32_t v = soundValue(t, 1, e); v != was[1]) s.priority = int(v);
        if (const uint32_t v = soundValue(t, 2, e); v != was[2]) s.setFlags(v);
        if (const uint32_t v = soundValue(t, 3, e); v != was[3]) s.lengthAdjust = int(int16_t(uint16_t(v)));
        if (const uint32_t v = soundValue(t, 4, e); v != was[4]) s.minVolume = int(v);
        if (e < old) continue;
        std::string& id = m.ids[e];
        if (id.empty()) {
            std::set<std::string> taken;
            for (const auto& [n, other] : m.ids) taken.insert(other);
            id = m.list.newId(s.file, taken);
        }
        s.id = id;
    }
    Bytes b;
    if (!m.list.write(want, b, err)) return false;
    const std::string text(b.begin(), b.end());
    const bool keep = m.had || text != m.opened;
    if (keep ? m.has && text == m.stored : !m.has) return true;
    const stardraft::ModFolderFiles files(shellState().data, m.folder);
    const std::string place = stardraft::campaignPlace(files, kSfxList);
    const fs::path file = files.file(place);
    std::string now;
    const bool there = stardraft::mod_plugins::readText(file, now);
    if (there != m.has || (there && now != m.stored)) return err = "rez\\sfx.json was changed by another program: not saved. Close the mod and open it again.", false;
    std::error_code ec;
    if (!keep) {
        fs::remove(file, ec);
        if (ec) return err = "cannot remove rez\\sfx.json (" + ec.message() + ")", false;
        m.has = false, m.stored.clear();
        return true;
    }
    fs::create_directories(file.parent_path(), ec);
    if (!stardraft::mod_plugins::writeText(file, text, err)) return false;
    m.has = true, m.stored = text;
    return true;
}

// The file of a sound from the disk in the mod, under sound\ ("" and `err`: it cannot be). One that is there already stays where it is.
std::string dataSoundCopy(const fs::path& from, std::string& err) {
    const stardraft::ModFolderFiles files(shellState().data, gModSounds.folder);
    std::ifstream in(from, std::ios::binary);
    const Bytes b((std::istreambuf_iterator<char>(in)), {});
    if (!in.is_open() || in.bad() || b.empty()) return err = "cannot read the file", "";
    const auto plain = [](const std::string& s) { return std::all_of(s.begin(), s.end(), [](unsigned char c) { return c >= 0x20 && c < 0x7F; }); };
    const std::u8string rel8 = fs::absolute(from).lexically_normal().lexically_relative(fs::absolute(files.file("sound")).lexically_normal()).generic_u8string();
    const std::string rel(rel8.begin(), rel8.end());
    if (!rel.empty() && rel != "." && !rel.starts_with("..") && fs::path(rel8).is_relative() && plain(rel)) return rel;
    const std::u8string stem8 = from.stem().u8string(), ext8 = from.extension().u8string();
    std::string stem(stem8.begin(), stem8.end());
    for (char& c : stem)
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) >= 0x7F) c = '_';
    for (int n = 1; n < 1000; ++n) {
        const std::string name = "Custom/" + stem + (n > 1 ? "_" + std::to_string(n) : "") + std::string(ext8.begin(), ext8.end());
        Bytes was;
        bool mod = false;
        std::string none;
        if (files.has("sound\\" + name)) {
            if (!files.read("sound\\" + name, was, mod, none) || was != b) continue;
            return name;
        }
        return files.write("sound\\" + name, b, err) ? name : "";
    }
    return err = "there are too many files with this name", "";
}
// A new sound from a file. Its number (-1: `err`).
int dataSoundAdd(const fs::path& from, std::string& err) {
    DatTable* t = datTable(datTabOf("sfxdata"));
    if (!modSoundsOn() || !t) return -1;
    const std::string file = dataSoundCopy(from, err);
    if (file.empty()) return -1;
    auto rows = soundRows(*t);
    stardraft::SfxEntry e;
    e.priority = 1;
    rows.push_back(soundRow(e, soundFileNumber(file)));
    if (!t->setRows(rows, gModSounds.files, err)) return -1;
    dataRefCountsChanged();
    dataSaveChange();
    return t->schema().entries - 1;
}
// Another file for one sound; other sounds with the same file keep it.
bool dataSoundReplace(int sound, const fs::path& from, std::string& err) {
    DatTable* t = datTable(datTabOf("sfxdata"));
    if (!modSoundsOn() || !t || sound < 0 || sound >= t->schema().entries) return false;
    const std::string file = dataSoundCopy(from, err);
    if (file.empty()) return false;
    auto rows = soundRows(*t);
    rows[size_t(sound)][0] = uint32_t(soundFileNumber(file));
    if (!t->setRows(rows, gModSounds.files, err)) return false;
    dataRefCountsChanged();
    dataSaveChange();
    return true;
}
// The list of the open map's mod (nullptr: the map has none).
const stardraft::SfxList* mapModSounds() {
    static stardraft::SfxList list;
    static const GameData* of = nullptr;
    static uint64_t at = 0;
    if (tabMod().empty()) return nullptr;
    const GameData& data = shellState().ed->gameData();
    if (of != &data || at != data.generation()) {
        of = &data, at = data.generation();
        Bytes b;
        std::string err;
        if (!data.readFile(kSfxList, b, err) || !list.read(b, err)) list = {}, shellLogLine(tr(L"Could not read the sound list: ") + trMessage(err));
    }
    return list.sounds().empty() ? nullptr : &list;
}
