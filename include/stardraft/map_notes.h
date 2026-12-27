#pragma once

// Map notes (docs/spec/map-objects.md, "Map notes"): lines, shapes, texts and images that a mapper puts over the terrain to
// plan the map. They are a file of the map's archive (kMapNotesFile), so that they are saved with the map and each undo
// step has them; the game does not read it, and an export leaves it out unless the user keeps it. Places are map pixels.
// An image's picture is a file of its own (notePictureFile): a change of a note does not write it again, and two notes can
// show the same one.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

inline constexpr const char* kMapNotesFile = "stardraft\\map-notes.json";

struct MapNote {
    enum class Kind { Stroke, Text, Image };
    using Points = std::vector<std::pair<int, int>>;
    Kind kind = Kind::Stroke;
    uint32_t id = 0;  // the same while the note changes (a shared map tells with it which note an edit is of); 0: none yet
    uint32_t color = 0xFFFFFF;  // 0xRRGGBB
    // Stroke: a line through the points; closed: from the last to the first too; fill: percent, the inside in the color
    // (closed only; 0: the outline alone).
    Points pts;
    int width = 4;
    bool closed = false;
    int fill = 0;
    // Text: its top left corner, UTF-8 with '\n' between the lines, the letters' height; background: on a card in the
    // color (the letters black or white); shadow: a dark shadow under the letters (without a card).
    int x = 0, y = 0;  // (an image: its top left corner too)
    std::string text;
    int size = 24;
    bool background = false, shadow = true;
    // Image: the picture's id (notePictureId), its size on the map, and how much shows through it (percent; 0: solid).
    uint32_t picture = 0;
    int w = 0, h = 0;
    int transparency = 0;
    // All of them: the name in the list (UTF-8; empty: made of what the note is), a lock against clicks and changes on the
    // map, and the level: a note of a higher one is over the others (the list is in this order; the same: as they come).
    std::string name;
    bool locked = false;
    int level = 0;
    bool operator==(const MapNote&) const = default;
};

struct NoteBox {
    int left = 0, top = 0, right = 0, bottom = 0;
};

struct MapNotes {
    static constexpr int kMaxWidth = 256, kMinText = 8, kMaxText = 256;
    static constexpr size_t kMaxNotes = 20000, kMaxPoints = 20000, kMaxLetters = 4000, kMaxName = 120;  // (one note's points; its text's and its name's bytes)
    static constexpr int kMaxLevel = 1 << 28;
    std::vector<MapNote> items;  // from the bottom up (by their levels)
    void giveIds();  // a note with no id, or with the id of one before it, gets a new one (random: no other user makes the same)
    void sort();     // by their levels
    // The notes at the places `which` go, in their order, to be before the note that is at `to` now (items.size(): on top).
    void reorder(const std::vector<int>& which, size_t to);
    // The version is 1 while no note has what a program of version 1 (0.9.8) does not know, so that it opens these too.
    Bytes serialize() const;
    // False: not a notes file, or one of a newer version. A note that is damaged is left out. Each note has its own id.
    static bool parse(const Bytes& data, MapNotes& out);
    bool operator==(const MapNotes&) const = default;
};

// A note in few bytes, for a shared map (collab.h). unpackNote: false for bytes that packNote would not make.
Bytes packNote(const MapNote& n);
bool unpackNote(const uint8_t* p, size_t n, MapNote& out);

// --- The pictures of images --------------------------------------------------------------------------------------------------
constexpr size_t kMaxNotePicture = 240 * 1024;  // (three of them fit in a shared map's notes: collab.cpp)
constexpr int kMaxNotePictureSide = 2048;
uint32_t notePictureId(const Bytes& file);      // of its bytes: the same picture has the same id. Never 0
std::string notePictureFile(uint32_t id);       // its name in the map's archive
bool isNotePictureFile(const std::string& name);
// The size of a picture's file: a PNG or a JPEG, not larger than the limits. False: it is no such file.
bool notePictureSize(const Bytes& file, int& width, int& height);
// Pixels (RGBA) as a file within the limits: a JPEG or a PNG, whichever is smaller, with fewer pixels when it takes that. A
// picture with transparent pixels is a PNG. False: no size, or it does not get small enough.
bool makeNotePicture(const uint8_t* rgba, int width, int height, Bytes& out);
std::vector<uint32_t> notePictures(const std::vector<MapNote>& notes);  // the ids that the notes use, each once, in order
// A picture for a shared map. The first byte after the id tells it from a note. unpackNotePicture: false for a file that is
// not within the limits, or not the one of its id.
Bytes packNotePicture(const Bytes& file);
bool unpackNotePicture(const uint8_t* p, size_t n, uint32_t& id, Bytes& file);

void moveNote(MapNote& n, int dx, int dy);
// The box of a stroke with its width, or of an image (a text: its corner only; its size is the font's).
NoteBox noteBox(const MapNote& n);
// The stroke is at (x, y), or `slack` pixels from it: its line, and the inside of a filled one. An image: in its box.
bool noteHit(const MapNote& n, double x, double y, double slack);
// A stroke without the part inside the circle: the pieces that stay (none: all of it went); a filled shape goes whole.
// nullopt: the circle does not touch it (an image: always).
std::optional<std::vector<MapNote>> eraseNote(const MapNote& n, double x, double y, double radius);
// A drawn line without the points that are less than `tolerance` pixels off the line of their neighbors.
MapNote::Points simplifyLine(const MapNote::Points& pts, double tolerance);
// The inside of a closed line (also one that crosses itself) as four-cornered pieces that do not overlap.
struct NotePoint {
    float x = 0, y = 0;
};
std::vector<std::array<NotePoint, 4>> fillPieces(const MapNote::Points& pts);

}  // namespace stardraft
