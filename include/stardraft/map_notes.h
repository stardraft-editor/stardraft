#pragma once

// Map notes (docs/spec/map-objects.md, "Map notes"): lines, shapes and texts that a mapper draws over the terrain to
// plan the map. They are a file of the map's archive (kMapNotesFile), so that they are saved with the map and each undo
// step has them; the game does not read it, and an export leaves it out unless the user keeps it. Places are map pixels.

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
    enum class Kind { Stroke, Text };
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
    int x = 0, y = 0;
    std::string text;
    int size = 24;
    bool background = false, shadow = true;
    bool operator==(const MapNote&) const = default;
};

struct NoteBox {
    int left = 0, top = 0, right = 0, bottom = 0;
};

struct MapNotes {
    static constexpr int kMaxWidth = 256, kMinText = 8, kMaxText = 256;
    static constexpr size_t kMaxNotes = 20000, kMaxPoints = 20000, kMaxLetters = 4000;  // (one note's points; its text's bytes)
    std::vector<MapNote> items;  // from the bottom up
    void giveIds();  // a note with no id, or with the id of one before it, gets a new one (random: no other user makes the same)
    Bytes serialize() const;
    // False: not a notes file, or one of a newer version. A note that is damaged is left out. Each note has its own id.
    static bool parse(const Bytes& data, MapNotes& out);
    bool operator==(const MapNotes&) const = default;
};

// A note in few bytes, for a shared map (collab.h). unpackNote: false for bytes that packNote would not make.
Bytes packNote(const MapNote& n);
bool unpackNote(const uint8_t* p, size_t n, MapNote& out);

void moveNote(MapNote& n, int dx, int dy);
// The box of a stroke with its width (a text: its corner only; its size is the font's).
NoteBox noteBox(const MapNote& n);
// The stroke is at (x, y), or `slack` pixels from it: its line, and the inside of a filled one.
bool noteHit(const MapNote& n, double x, double y, double slack);
// A stroke without the part inside the circle: the pieces that stay (none: all of it went); a filled shape goes whole.
// nullopt: the circle does not touch it.
std::optional<std::vector<MapNote>> eraseNote(const MapNote& n, double x, double y, double radius);
// A drawn line without the points that are less than `tolerance` pixels off the line of their neighbors.
MapNote::Points simplifyLine(const MapNote::Points& pts, double tolerance);
// The inside of a closed line (also one that crosses itself) as four-cornered pieces that do not overlap.
struct NotePoint {
    float x = 0, y = 0;
};
std::vector<std::array<NotePoint, 4>> fillPieces(const MapNote::Points& pts);

}  // namespace stardraft
