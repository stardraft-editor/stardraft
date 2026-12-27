// Map notes (stardraft/map_notes.h): the file, the hits, the eraser, the fills, and the Editor's undo, resize and save.
//
// usage: map_notes_test <install dir> <scratch dir>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "stardraft/editor.h"
#include "stardraft/game_data.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}
static MapNote line(MapNote::Points pts, int width, bool closed = false, int fill = 0) {
    MapNote n;
    n.pts = std::move(pts), n.width = width, n.closed = closed, n.fill = fill, n.color = 0x12AB34;
    return n;
}
// A picture of w x h pixels: colors that do not compress well, one corner clear when `clear`.
static Bytes picture(int w, int h, bool clear) {
    std::vector<uint8_t> px(size_t(w) * size_t(h) * 4);
    uint32_t r = 7;
    for (size_t i = 0; i < px.size(); ++i) r = r * 1664525 + 1013904223, px[i] = i % 4 == 3 ? 255 : uint8_t(r >> 24);
    if (clear) px[3] = 0;
    Bytes out;
    return makeNotePicture(px.data(), w, h, out) ? out : Bytes{};
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
static double area(const std::vector<std::array<NotePoint, 4>>& pieces) {
    double a = 0;
    for (const auto& p : pieces) a += ((p[1].x - p[0].x) + (p[2].x - p[3].x)) / 2.0 * (p[3].y - p[0].y);
    return a;
}

int main(int argc, char** argv) {
    if (argc < 3) return std::fprintf(stderr, "usage: map_notes_test <install dir> <scratch dir>\n"), 2;

    MapNotes notes;
    notes.items.push_back(line({{-5, 2}, {40, 50}}, 7));
    notes.items.push_back(line({{0, 0}, {64, 0}, {64, 64}}, 3, true, 40));
    MapNote text;
    text.kind = MapNote::Kind::Text, text.x = 100, text.y = 200, text.size = 32, text.background = true, text.shadow = false, text.color = 0xFFCC00;
    text.text = "Main \"base\"\nr\xC3\xA5mp";
    notes.items.push_back(text);
    notes.items.push_back(text);
    notes.items[3].id = 77, notes.items[2].id = 77;
    notes.giveIds();
    check(notes.items[2].id == 77 && notes.items[3].id && notes.items[3].id != 77 && notes.items[0].id, "each note has its own id");

    {  // The file.
        MapNotes back;
        check(MapNotes::parse(notes.serialize(), back) && back == notes, "the file reads as it was written");
        check(MapNotes::parse(MapNotes{}.serialize(), back) && back.items.empty(), "no notes");
        check(!MapNotes::parse(bytes("{\"version\": 9, \"notes\": []}"), back), "a newer version does not read");
        check(!MapNotes::parse(bytes("{\"version\": 1, \"notes\": ["), back), "a short file does not read");
        check(MapNotes::parse(bytes("{\"notes\": [3, {\"kind\": \"line\"}, {\"kind\": \"line\", \"width\": 1e300, \"points\": [1, -1e300, 5]}, {\"kind\": \"text\", \"text\": \"\"}]}"), back) &&
                  back.items.size() == 1 && back.items[0].width == MapNotes::kMaxWidth && back.items[0].pts.size() == 1,
              "damaged notes are left out, large numbers are kept in range");
    }
    {  // In few bytes (a shared map).
        bool same = true, bad = false;
        for (const MapNote& n : notes.items) {
            MapNote back;
            const Bytes b = packNote(n);
            same = same && unpackNote(b.data(), b.size(), back) && back == n;
            for (size_t k = 0; k < 8 && !bad; ++k) bad = unpackNote(b.data(), k, back);
        }
        MapNote back;
        Bytes loose = packNote(notes.items[0]);
        loose.back() |= 128, loose.push_back(0);
        check(same && !bad && !unpackNote(loose.data(), loose.size(), back), "a note in bytes and back; other bytes are refused");
    }
    const Bytes shot = picture(40, 20, true);
    MapNote image;
    image.kind = MapNote::Kind::Image, image.picture = notePictureId(shot), image.x = -10, image.y = 30, image.w = 400, image.h = 200, image.transparency = 35, image.id = 501;
    image.name = "Sketch \"1\"", image.locked = true, image.level = -1024;
    {  // Images, names, locks and levels: a file of version 2; without them version 1, which 0.9.8 reads.
        MapNotes with = notes, back;
        with.items.insert(with.items.begin(), image);
        const auto text = [](const MapNotes& n) { const Bytes b = n.serialize(); return std::string(b.begin(), b.end()); };
        check(MapNotes::parse(with.serialize(), back) && back == with, "an image, its name, its lock and its level read as they were written");
        check(text(notes).find("\"version\": 1,") != std::string::npos && text(with).find("\"version\": 2,") != std::string::npos, "the version is 1 while the notes have nothing new");
        MapNote packed;
        const Bytes b = packNote(image);
        check(unpackNote(b.data(), b.size(), packed) && packed == image, "an image in bytes and back");
        check(noteHit(image, 0, 40, 0) && !noteHit(image, 395, 40, 0) && !eraseNote(image, 50, 50, 20), "an image is hit in its box, the eraser leaves it");
        check(MapNotes::parse(bytes("{\"version\": 1, \"notes\": [{\"kind\": \"text\", \"id\": 5, \"color\": \"#ff0000\", \"x\": 1, \"y\": 2, \"size\": 28, \"background\": false, \"shadow\": true, \"text\": \"0.9.8\"}]}"), back) &&
                  back.items.size() == 1 && back.items[0].text == "0.9.8" && !back.items[0].locked && back.items[0].name.empty(),
              "a file of 0.9.8 reads");
    }
    {  // The order.
        MapNotes n;
        for (int k = 1; k <= 5; ++k) n.items.push_back(line({{k, k}}, 2)), n.items.back().id = uint32_t(k);
        const auto order = [&] {
            std::string s;
            for (const MapNote& m : n.items) s += char('0' + m.id);
            return s;
        };
        const auto sorted = [&] { return std::is_sorted(n.items.begin(), n.items.end(), [](const MapNote& a, const MapNote& b) { return a.level < b.level; }); };
        n.reorder({4}, 0);
        check(order() == "51234" && sorted() && n.items[1].level == n.items[2].level, "to the back: only its own level changes");
        n.reorder({0, 2}, 4);
        check(order() == "13524" && sorted(), "two notes between others");
        n.reorder({1}, 5);
        check(order() == "15243" && sorted(), "to the front");
        MapNotes back;
        check(MapNotes::parse(n.serialize(), back) && back == n, "the file keeps the order");
    }
    {  // Pictures.
        int w = 0, h = 0;
        check(notePictureSize(shot, w, h) && w == 40 && h == 20 && shot[1] == 'P', "a picture with a clear pixel is a PNG of its size");
        const Bytes large = picture(3000, 1500, false);
        check(!large.empty() && large.size() <= kMaxNotePicture && notePictureSize(large, w, h) && w <= kMaxNotePictureSide && std::abs(w - 2 * h) <= 2, "a large one gets smaller, with its proportions");
        check(!picture(1500, 1500, true).empty(), "a large one with a clear pixel too");
        uint32_t id = 0;
        Bytes file, packed = packNotePicture(shot);
        MapNote none;
        check(unpackNotePicture(packed.data(), packed.size(), id, file) && file == shot && id == image.picture && !unpackNote(packed.data(), packed.size(), none), "a picture in bytes and back; it is no note");
        packed.back() ^= 1;
        check(!unpackNotePicture(packed.data(), packed.size(), id, file), "a picture that is not the one of its id is refused");
        check(!notePictureSize(bytes("GIF89a, or something else entirely"), w, h) && !notePictureSize(Bytes(shot.begin(), shot.begin() + 20), w, h), "other files are refused");
        check(isNotePictureFile(notePictureFile(1)) && !isNotePictureFile(kMapNotesFile), "a picture's file name");
    }
    {  // Hits.
        const MapNote a = line({{0, 0}, {100, 0}}, 10), box = line({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, 4, true), filled = line(box.pts, 4, true, 30);
        check(noteHit(a, 50, 5, 0) && !noteHit(a, 50, 6, 0) && noteHit(a, 50, 6, 2) && !noteHit(a, 107, 0, 0), "a line has its width");
        check(!noteHit(box, 50, 50, 0) && noteHit(box, 0, 50, 0) && noteHit(filled, 50, 50, 0), "an outline is open inside, a filled shape is not");
    }
    {  // The eraser.
        const MapNote a = line({{0, 0}, {100, 0}}, 2);
        check(!eraseNote(a, 50, 40, 10), "the eraser does not touch it");
        const auto two = eraseNote(a, 50, 0, 9);
        check(two && two->size() == 2 && (*two)[0].pts == MapNote::Points{{0, 0}, {40, 0}} && (*two)[1].pts == MapNote::Points{{60, 0}, {100, 0}}, "a line becomes two");
        check(eraseNote(a, 50, 0, 200) && eraseNote(a, 50, 0, 200)->empty(), "a large eraser takes all of it");
        const auto open = eraseNote(line({{0, 0}, {100, 0}, {100, 100}, {0, 100}}, 2, true), 100, 50, 9);
        check(open && open->size() == 1 && !(*open)[0].closed && (*open)[0].pts.front() == std::pair{100, 60} && (*open)[0].pts.back() == std::pair{100, 40} && (*open)[0].pts.size() == 6,
              "an outline opens, in one piece");
        check(eraseNote(line({{0, 0}, {100, 0}, {100, 100}}, 2, true, 50), 80, 30, 2)->empty(), "a filled shape goes whole");
        check(eraseNote(line({{5, 5}}, 4), 5, 5, 3)->empty(), "a dot");
    }
    {  // Simpler lines, and fills.
        check(simplifyLine({{0, 0}, {10, 0}, {20, 1}, {30, 0}, {30, 30}}, 1.5) == MapNote::Points{{0, 0}, {30, 0}, {30, 30}}, "a line without its needless points");
        check(std::abs(area(fillPieces({{0, 0}, {100, 0}, {100, 100}, {0, 100}})) - 10000) < 1, "a square's fill");
        check(std::abs(area(fillPieces({{0, 0}, {100, 0}, {100, 100}, {50, 50}, {0, 100}})) - 7500) < 1, "a concave shape's fill");
        check(std::abs(area(fillPieces({{0, 0}, {100, 100}, {100, 0}, {0, 100}})) - 5000) < 1, "the fill of a shape that crosses itself");
    }

    // The Editor: undo, the step's name, a resize, saving.
    GameData data;
    std::string error;
    if (!data.open(argv[1], error)) return std::fprintf(stderr, "%s\n", error.c_str()), 2;
    Editor ed(data);
    check(ed.newMap(64, 64, 0, 2, error), "a new map");
    ed.setArchiveFiles({{kMapNotesFile, notes.serialize()}});
    check(ed.undoStepName(0).text == std::string("Change the map notes"), "the undo step's name");
    const auto now = [&] {
        MapNotes n;
        if (const ArchiveFile* f = ed.archiveFile(kMapNotesFile)) MapNotes::parse(f->data, n);
        return n;
    };
    ed.undo();
    check(!ed.archiveFile(kMapNotesFile), "undo takes the notes away");
    ed.redo();
    check(now() == notes, "redo brings them back");
    check(ed.resizeMap(96, 96, 0, 16, 8, 2, error), "a resize");
    MapNotes moved = notes;
    for (MapNote& n : moved.items) moveNote(n, 16 * 32, 8 * 32);
    check(now() == moved, "the notes move with the terrain");
    ed.undo();
    check(now() == notes && ed.width() == 64, "one undo for the size and the notes");
    ed.redo();
    check(now() == moved, "and one redo");
    const fs::path file = fs::path(argv[2]) / "map_notes_test.scx";
    check(ed.save(file, error), "saves");
    Editor again(data);
    check(again.open(file, error), "opens");
    MapNotes saved;
    const ArchiveFile* f = again.archiveFile(kMapNotesFile);
    check(f && MapNotes::parse(f->data, saved) && saved == moved, "the map's file has the notes");
    std::error_code ec;
    fs::remove(file, ec);

    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
